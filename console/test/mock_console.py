"""Имитация консоли на компьютере: те же маршруты, что в прошивке, но Python + настоящая игровая логика."""
import asyncio, ctypes, json, math, os, re, sys, time, aiohttp
from aiohttp import web

lib = ctypes.CDLL('/tmp/libgame.so')
lib.g_target.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_float)]
lib.g_pos.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_float)]
lib.g_step.argtypes = [ctypes.c_float]
HERE = os.path.dirname(os.path.abspath(__file__))
MUSIC = '/tmp/mock_music'; os.makedirs(MUSIC, exist_ok=True)
WEB = os.path.join(HERE, '..', 'web', 'index.html')
BUF = ctypes.create_string_buffer(3072)
clients = {}; next_id = [1]
console_bot = [False]
MIME = {'mp3':'audio/mpeg','m4a':'audio/mp4','aac':'audio/aac','ogg':'audio/ogg','opus':'audio/ogg','wav':'audio/wav','flac':'audio/flac','webm':'audio/webm'}

def msg(fn):
    n = fn(BUF, len(BUF)); assert n > 0, 'json overflow'
    return BUF.raw[:n].decode()
async def bcast(text):
    for ws in list(clients.values()):
        try: await ws.send_str(text)
        except Exception: pass

async def index(r): return web.Response(body=open(WEB,'rb').read(), content_type='text/html')
def valid_id(i): return re.fullmatch(r't\d{6}\.[a-z0-9]{2,4}', i or '') is not None
async def tracks(r):
    out = []
    for f in sorted(os.listdir(MUSIC)):
        if f.endswith('.txt'): continue
        t = open(os.path.join(MUSIC, f.rsplit('.',1)[0] + '.txt'), encoding='utf-8').read() if os.path.exists(os.path.join(MUSIC, f.rsplit('.',1)[0] + '.txt')) else f
        out.append({'id': f, 'title': t, 'size': os.path.getsize(os.path.join(MUSIC, f))})
    return web.json_response(out)
async def info(r):
    used = sum(os.path.getsize(os.path.join(MUSIC, f)) for f in os.listdir(MUSIC))
    return web.json_response({'total': 13_000_000, 'free': 13_000_000 - used, 'ip': '127.0.0.1'})
async def stream(r):
    i = r.query.get('id'); p = os.path.join(MUSIC, i or '')
    if not valid_id(i) or not os.path.exists(p): return web.Response(status=404)
    return web.FileResponse(p, headers={'Content-Type': MIME[i.rsplit('.',1)[1]]})   # aiohttp сам делает Range
async def upload(r):
    ext = r.query.get('ext', ''); title = r.query.get('title', '')
    if ext not in MIME: return web.Response(status=400, text='bad ext')
    seq = 1 + max([int(f[1:7]) for f in os.listdir(MUSIC) if f.endswith('.' + ext) or f.endswith('.txt')] + [0])
    tid = 't%06d' % seq
    rd = await r.multipart(); part = await rd.next()
    with open(f'{MUSIC}/{tid}.{ext}', 'wb') as f:
        while True:
            c = await part.read_chunk(8192)
            if not c: break
            f.write(c)
    open(f'{MUSIC}/{tid}.txt', 'w', encoding='utf-8').write(title)
    return web.Response(status=201, text='ok')
async def delete(r):
    i = r.query.get('id')
    if not valid_id(i): return web.Response(status=400)
    for p in (f'{MUSIC}/{i}', f'{MUSIC}/{i.rsplit(".",1)[0]}.txt'):
        if os.path.exists(p): os.remove(p)
    return web.Response(text='ok')

async def ws_handler(r):
    ws = web.WebSocketResponse(); await ws.prepare(r)
    cid = 'w%d' % next_id[0]; next_id[0] += 1; clients[cid] = ws
    slot = lib.g_add(cid.encode())
    await ws.send_str(json.dumps({'t': 'welcome', 'id': cid}))
    await ws.send_str(msg(lib.g_lobby))
    async for m in ws:
        if m.type != aiohttp.WSMsgType.TEXT: continue
        d = json.loads(m.data); s = lib.g_find(cid.encode())
        if d['t'] == 'join': lib.g_name(s, d.get('name', '').encode())
        elif d['t'] == 'ready': lib.g_ready(s, 1 if d.get('v') else 0)
        elif d['t'] == 'game': lib.g_mode(1 if d.get('v') == 'space' else 0)
        elif d['t'] == 'input':
            k = {'left':1,'right':2,'up':4,'fire':8}; lib.g_keys(s, sum(k.get(x,0) for x in d.get('keys',[])))
    del clients[cid]; lib.g_remove(cid.encode()); await bcast(msg(lib.g_lobby))
    return ws

def bot_keys(me, t):
    o = (ctypes.c_float*4)(); lib.g_target(me, o)
    p = (ctypes.c_float*4)(); lib.g_pos(me, p)
    if o[0] < 0 or p[3] <= 0: return 0
    diff = math.atan2(o[1]-p[1], o[0]-p[0]) - p[2]
    while diff > math.pi: diff -= 2*math.pi
    while diff < -math.pi: diff += 2*math.pi
    if (t // 45) % 4 == 3: return 4 | 1
    k = 2 if diff > .08 else 1 if diff < -.08 else 8
    if abs(diff) < .5 and o[2] > 3600: k |= 4
    return k

async def game_loop():
    c = lib.g_add(b'c'); lib.g_name(c, 'Консоль'.encode()); t = 0
    while True:
        await asyncio.sleep(1/30); t += 1
        if console_bot[0]:
            if lib.g_phase() == 0:
                lib.g_ready(c, 1)
            lib.g_keys(c, bot_keys(c, t))
        lib.g_step(1/30)
        ev = lib.g_events()
        if ev & 2: await bcast(msg(lib.g_start))
        if ev & 4: await bcast(msg(lib.g_winner))
        if ev & 8: await bcast('{"t":"end"}')
        if ev & 1: await bcast(msg(lib.g_lobby))
        if lib.g_phase() == 1: await bcast(msg(lib.g_state))

async def toggle_bot(r):
    console_bot[0] = r.query.get('on') == '1'; return web.Response(text='ok')

async def main(port):
    lib.g_init(777)
    app = web.Application(client_max_size=50*1024*1024)
    app.add_routes([web.get('/', index), web.get('/api/tracks', tracks), web.get('/api/info', info), web.get('/stream', stream),
                    web.post('/upload', upload), web.post('/api/delete', delete), web.get('/ws', ws_handler), web.get('/_bot', toggle_bot)])
    run = web.AppRunner(app); await run.setup(); await web.TCPSite(run, '127.0.0.1', port).start()
    print('mock console on', port, flush=True)
    await game_loop()

if __name__ == '__main__': asyncio.run(main(int(sys.argv[1]) if len(sys.argv) > 1 else 8099))
