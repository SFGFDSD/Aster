#!/usr/bin/env python3
"""Kill ONLY an isolated child VM after a committed write, and with an open
uncommitted transaction. The prior committed data must be readable. No claim
of power-loss resistance for the host disk or an unfinished website save.
"""

from ordinary import *
import ordinary
from driver import sha

extra = """if(k=='z'){
 const txn=db.transaction('notes','readwrite'),store=txn.objectStore('notes');
 const r=store.put({n:9,a:value(9)},'item');
 r.onsuccess=()=>{const hold=()=>{const q=store.getKey('item');q.onsuccess=hold};hold();post('active',9)};return
}"""
ordinary.page = ordinary.page.replace("if(k=='r')", extra + "if(k=='r')", 1)


def run(img, where):
    w = P(where)
    w.mkdir()
    seed = P(img)
    old = sha(seed)
    with ThreadingHTTPServer(("127.0.0.1", 8765), Samples) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        for n in range(3):
            path = w / str(n)
            vm = VM(seed, path, ram=1520, net=True)
            before = sha(seed)
            try:
                u = vm.__enter__()
                u.keys("f1")
                u.wait(0.8)
                v = read(u, open_url(u))
                u.shot("sample")
                if n:
                    require(v[:5] == [1, 1, 1, 0, 0] and v[6], "bad cold recovery")
                if n == 0:
                    require(command(u, "w", "saved"), "no write")
                    require(command(u, "r")[:3] == [1] * 3, "no readback")
                    u.wait(7.4)
                    u.shot("committed")
                if n == 1:
                    require(command(u, "z", "active") == [9], "no active transaction")
                if n == 2:
                    u.power()
                    vm.__exit__(None, None, None)
                    break
                print("test-only power interruption", n, flush=True)
                vm.vm.kill()
                vm.vm.wait(15)
            finally:
                if n < 2:
                    vm.cleanup()
            require(before == sha(seed), "input changed")
            seed = path / "test.vdi"
            s = inspect(seed, accept=True)
            print("after interruption: root", s[2].generation, "fallback", s[4])
            require(not s[4], "root checksum")
        srv.shutdown()
    require(sha(P(img)) == old, "input changed")


if __name__ == "__main__":
    run(*sys.argv[1:3])
