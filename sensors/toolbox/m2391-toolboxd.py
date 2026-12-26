#!/usr/bin/env python3
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs
from importlib.machinery import SourceFileLoader
import json
helper = SourceFileLoader("helper", "/usr/local/bin/m2391-toolbox-helper").load_module()

import time, math, os

def solve_4x4(A, b):
    n = 4
    M = [A[i][:] + [b[i]] for i in range(n)]
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(M[r][col]))
        if abs(M[piv][col]) < 1e-9:
            return None
        M[col], M[piv] = M[piv], M[col]
        div = M[col][col]
        for j in range(col, n + 1):
            M[col][j] /= div
        for r in range(n):
            if r != col:
                f = M[r][col]
                for j in range(col, n + 1):
                    M[r][j] -= f * M[col][j]
    return [M[i][n] for i in range(n)]

def run_mag_cal(dur=8.0):
    pts = []
    t0 = time.time()
    last_s = -1
    while time.time() - t0 < dur:
        d = helper.read_sensors(touch_lease=True)
        mr = d.get('mag')
        # Use raw magnetometer samples if available
        try:
            with open('/run/m2391-sensors.json', 'r') as f:
                raw_d = json.load(f)
            mr = raw_d.get('mag_raw') or raw_d.get('mag')
            sc = raw_d.get('samples', 0)
        except Exception:
            sc = last_s
        if mr and len(mr) == 3 and sc != last_s:
            pts.append((float(mr[0]), float(mr[1]), float(mr[2])))
            last_s = sc
        time.sleep(0.08)
    if len(pts) < 15:
        return {"ok": False, "msg": f"采样太少 ({len(pts)} 帧)，请重试"}
    xs = [p[0] for p in pts]; ys = [p[1] for p in pts]; zs = [p[2] for p in pts]
    sx, sy, sz = max(xs)-min(xs), max(ys)-min(ys), max(zs)-min(zs)
    if min(sx, sy, sz) < 20.0:
        return {"ok": False, "msg": f"转动幅度不够 (X:{sx:.0f} Y:{sy:.0f} Z:{sz:.0f}μT)，请在空中画8字翻面"}
    # Least squares: 2*x*bx + 2*y*by + 2*z*bz + c = x^2+y^2+z^2
    A = [[0.0]*4 for _ in range(4)]
    b = [0.0]*4
    for x, y, z in pts:
        row = [2.0*x, 2.0*y, 2.0*z, 1.0]
        rhs = x*x + y*y + z*z
        for i in range(4):
            b[i] += row[i] * rhs
            for j in range(4):
                A[i][j] += row[i] * row[j]
    sol = solve_4x4(A, b)
    if not sol:
        return {"ok": False, "msg": "拟合失败，请换个远离磁铁/电脑的位置重试"}
    bx, by, bz, c = sol
    r2 = c + bx*bx + by*by + bz*bz
    if r2 <= 0:
        return {"ok": False, "msg": "拟合半径异常，请重试"}
    rad = math.sqrt(r2)
    if not (15.0 <= rad <= 100.0):
        return {"ok": False, "msg": f"地磁场强度异常 ({rad:.1f}μT)，请远离金属或电子设备"}
    # Preserve existing offset_deg if set
    off = 0.0
    cal_path = '/etc/m2391-mag-cal.json'
    if os.path.exists(cal_path):
        try:
            with open(cal_path, 'r') as f:
                off = float(json.load(f).get('offset_deg', 0.0))
        except Exception:
            pass
    out = {"bx": round(bx, 3), "by": round(by, 3), "bz": round(bz, 3), "r": round(rad, 2), "offset_deg": off, "samples": len(pts)}
    with open(cal_path, 'w') as f:
        json.dump(out, f)
    return {"ok": True, "msg": f"校准成功！|B|={rad:.1f}μT 偏置({bx:.1f},{by:.1f},{bz:.1f})", "cal": out}

class H(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args): pass
    def _send(self, obj):
        b = json.dumps(obj, ensure_ascii=False).encode('utf-8')
        self.send_response(200)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', str(len(b)))
        self.end_headers()
        self.wfile.write(b)
    def do_GET(self):
        u = urlparse(self.path)
        if u.path == '/status':
            self._send(helper.collect_status())
        elif u.path == '/sensors':
            self._send(helper.read_sensors(touch_lease=True))
        elif u.path == '/magcal':
            self._send(run_mag_cal(8.0))
        elif u.path == '/rtp':
            q = parse_qs(u.query)
            m = q.get('mode', ['click'])[0]
            if m not in ('tick', 'click', 'heavy', 'double', 'buzz', 'tick_nobst'):
                m = 'click'
            self._send(helper.rtp_play(m))
        elif u.path == '/dbl':
            self._send(helper.vibrate_double())
        elif u.path == '/vib':
            q = parse_qs(u.query)
            ms = max(5, min(1000, int(q.get('ms', ['10'])[0])))
            st = max(4096, min(65535, int(q.get('st', ['65535'])[0])))
            self._send(helper.vibrate(ms, st))
        else:
            self.send_response(404); self.end_headers()

ThreadingHTTPServer(('127.0.0.1', 18391), H).serve_forever()
