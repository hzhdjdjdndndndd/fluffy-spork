import asyncio, math, struct, wave, os, urllib.request
from playwright.async_api import async_playwright

def make_wav(path, secs, freq):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000)
        w.writeframes(b''.join(struct.pack('<h', int(6000*math.sin(2*math.pi*freq*i/16000))) for i in range(16000*secs)))
os.makedirs('/tmp/up', exist_ok=True)
make_wav('/tmp/up/Первая песня.wav', 30, 440); make_wav('/tmp/up/second.wav', 20, 660)
URL = 'http://127.0.0.1:8099/'
ok = lambda c, m: print(('PASS ' if c else 'FAIL ') + m) or c
results = []

async def main():
    async with async_playwright() as p:
        b = await p.chromium.launch(args=['--autoplay-policy=no-user-gesture-required'])
        ctx = await b.new_context(viewport={'width': 390, 'height': 844}, has_touch=True, is_mobile=True, color_scheme='dark')
        pg = await ctx.new_page()
        errs = []; pg.on('pageerror', lambda e: errs.append(str(e))); pg.on('console', lambda m: m.type == 'error' and errs.append(m.text))
        await pg.goto(URL); await pg.wait_for_timeout(500)
        results.append(ok(await pg.locator('#empty').is_visible(), 'пустой список показывает подсказку'))

        await pg.set_input_files('#file', ['/tmp/up/Первая песня.wav', '/tmp/up/second.wav'])
        await pg.wait_for_function("document.querySelectorAll('#tracks li').length === 2", timeout=8000)
        titles = await pg.eval_on_selector_all('#tracks .t', 'e => e.map(x => x.textContent)')
        results.append(ok(titles == ['Первая песня', 'second'], f'загрузка 2 файлов, кириллица в названии: {titles}'))
        results.append(ok('✔' in await pg.inner_text('#upstat'), 'статус загрузки: готово'))
        await pg.screenshot(path='/tmp/shot_music.png')

        await pg.click('#tracks li:first-child'); await pg.wait_for_timeout(1500)
        st = await pg.evaluate('({t: au.currentTime, p: au.paused, d: au.duration})')
        results.append(ok(not st['p'] and st['t'] > 0.8, f'трек играет: t={st["t"]:.2f} dur={st["d"]:.1f}'))
        await pg.evaluate("$('seek').value = 500; $('seek').dispatchEvent(new Event('change'))"); await pg.wait_for_timeout(800)
        t = await pg.evaluate('au.currentTime')
        results.append(ok(14 < t < 17, f'перемотка на середину (Range-запрос): {t:.1f} с'))
        await pg.click('#next'); await pg.wait_for_timeout(1000)
        results.append(ok('second' in await pg.inner_text('#now'), 'кнопка «следующий»'))
        await pg.click('#play'); await pg.wait_for_timeout(300)
        results.append(ok(await pg.evaluate('au.paused'), 'пауза'))
        await pg.click('#play'); await pg.wait_for_timeout(500)

        # ---- игры ----
        await pg.click('nav button[data-tab=games]'); await pg.wait_for_timeout(300)
        results.append(ok(await pg.locator('#mini').is_visible(), 'мини-плеер виден на вкладке игр'))
        await pg.screenshot(path='/tmp/shot_lobby.png')
        results.append(ok(await pg.locator('#ready').is_disabled(), 'до входа кнопка «Готов» неактивна'))
        await pg.fill('#name', 'Аня'); await pg.click('#join'); await pg.wait_for_timeout(400)
        pl = await pg.eval_on_selector_all('#plist li span:first-child', 'e => e.map(x => x.textContent)')
        results.append(ok(pl == ['Консоль', 'Аня (вы)'], f'лобби: {pl}'))
        urllib.request.urlopen('http://127.0.0.1:8099/_bot?on=1').read()   # «человек за консолью» готов и играет
        await pg.click('#games button[data-g=arena]'); await pg.click('#ready'); await pg.wait_for_timeout(700)
        results.append(ok(await pg.locator('#game').is_visible(), 'игра стартовала, canvas виден'))
        results.append(ok(await pg.evaluate("document.body.classList.contains('ingame')"), 'режим игры: навигация скрыта'))
        await pg.keyboard.down('ArrowUp'); await pg.keyboard.down(' '); await pg.wait_for_timeout(1200)
        await pg.screenshot(path='/tmp/shot_arena.png')
        results.append(ok(await pg.evaluate('state && state.players.length === 2 && state.walls === undefined'), 'приходят state-кадры с 2 игроками'))
        results.append(ok(not await pg.evaluate('au.paused'), 'музыка продолжает играть во время игры'))
        await pg.keyboard.up('ArrowUp'); await pg.keyboard.up(' ')
        await pg.wait_for_function("$('result').textContent.includes('Победил')", timeout=90000)
        w = await pg.inner_text('#result'); results.append(ok(True, f'победитель объявлен: {w}'))
        await pg.wait_for_function("!inGame", timeout=10000)
        results.append(ok(await pg.locator('#lobby').is_visible(), 'после раунда вернулись в лобби'))

        # космос
        await pg.click('#games button[data-g=space]'); await pg.wait_for_timeout(300)
        await pg.click('#ready'); await pg.wait_for_timeout(1500)
        results.append(ok(await pg.evaluate("game === 'space' && inGame && state && state.rocks && state.rocks.length >= 4"), 'космос: астероиды приходят'))
        await pg.screenshot(path='/tmp/shot_space.png')
        await pg.wait_for_function("!inGame", timeout=90000)

        # удаление
        await pg.click('nav button[data-tab=music]'); pg.on('dialog', lambda d: asyncio.ensure_future(d.accept()))
        await pg.click('#tracks li:first-child .del'); await pg.wait_for_function("document.querySelectorAll('#tracks li').length === 1", timeout=5000)
        results.append(ok(True, 'удаление трека'))
        results.append(ok(not errs, f'ошибок в консоли браузера нет {errs[:3]}'))
        await b.close()
    print(f'\n{sum(results)}/{len(results)} проверок пройдено')
asyncio.run(main())
