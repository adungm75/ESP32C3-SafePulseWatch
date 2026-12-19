"""Native fault-injection tests. Run with Python 3, GCC and libubsan on Linux."""
from pathlib import Path
import subprocess, tempfile
root = Path(__file__).resolve().parents[1]
src = root / 'main'
def section(name, a, b=None):
    data = (src / name).read_text()
    start = data.index(a)
    return data[start:data.index(b,start) if b else None]
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    code = (root/'tests/host.c').read_text()
    code = code.replace('/* STORAGE */',section('main.c','static Core c','void app_main'))
    code = code.replace('/* TRANSPORT */',section('radio.c','void transport_tick','void link_status'))
    code = code.replace('/* OLED */',section('screen.c','static void worker','void screen_start'))
    code = code.replace('/* PWM */',section('board.c','static bool pwm_ready','static bool imu'))
    code = code.replace('/* FIFO */',section('board.c','static uint32_t unpack'))
    code = code.replace('/* LOOP */',section('main.c','  uint32_t last = 0'))
    (path/'tests.c').write_text(code)
    subprocess.run(['gcc','-std=gnu11','-O1','-g','-fsanitize=undefined,bounds',
        '-fno-sanitize-recover=all','-I',src,path/'tests.c',src/'core.c',src/'ui.c',
        '-lm','-o',path/'tests'],check=True)
    subprocess.run([path/'tests'],check=True)
    subprocess.run(['gcc','-std=gnu11','-O2','-I',src,root/'tests/compare.c',
        src/'core.c','-lm','-o',path/'compare'],check=True)
    subprocess.run([path/'compare'],check=True)
