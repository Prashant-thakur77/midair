/* IPC (host transport): request/reply, pulses, refusal status, and the
 * disconnect event when a client exits normally or is killed. */
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "check.h"
#include "ipc.h"

static ipc_event ev;

static void expect(ipc_server *s, ipc_ev_kind k)
{
    CHECK(ipc_server_wait(s, &ev, 2000) == 0);
    if (ev.kind != k)
        fprintf(stderr, "expected event %d, got %d\n", k, ev.kind);
    CHECK(ev.kind == k);
}

int main(void)
{
    char dir[] = "/tmp/midair-ipc-XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    setenv("MIDAIR_RUN", dir, 1);
    ipc_server *s = ipc_server_open("t1");
    CHECK(s != NULL);
    CHECK(ipc_connect("nobody") < 0);

    /* child: send a request, wait for the reply, pulse, exit */
    pid_t c = fork();
    if (c == 0) {
        int co = ipc_connect("t1");
        if (co < 0)
            _exit(10);
        uint32_t q = 41, r = 0;
        int32_t st = ipc_send(co, 7, &q, sizeof q, &r, sizeof r);
        if (st != 0 || r != 42)
            _exit(11);
        st = ipc_send(co, 8, &q, sizeof q, NULL, 0);
        if (st != -3)
            _exit(12);
        if (ipc_pulse(co, 5, 99) != 0)
            _exit(13);
        _exit(0);
    }
    expect(s, IPC_EV_CONNECT);
    CHECK(ev.pid == c);
    CHECK(ev.uid == getuid());
    int id = ev.client;
    expect(s, IPC_EV_MSG);
    CHECK(ev.code == 7 && ev.len == 4 && ev.client == id);
    uint32_t q;
    memcpy(&q, ev.data, 4);
    q++;
    CHECK(ipc_reply(s, ev.rcvid, 0, &q, sizeof q) == 0);
    expect(s, IPC_EV_MSG);
    CHECK(ev.code == 8);
    CHECK(ipc_reply(s, ev.rcvid, -3, NULL, 0) == 0);
    expect(s, IPC_EV_PULSE);
    CHECK(ev.code == 5 && ev.value == 99);
    expect(s, IPC_EV_DISCONNECT);
    CHECK(ev.client == id && ev.pid == c);
    int wst = 0;
    waitpid(c, &wst, 0);
    CHECK(WIFEXITED(wst) && WEXITSTATUS(wst) == 0);

    /* a killed client is a disconnect too, at once */
    c = fork();
    if (c == 0) {
        int co = ipc_connect("t1");
        (void)co;
        pause();
        _exit(0);
    }
    expect(s, IPC_EV_CONNECT);
    int id2 = ev.client;
    CHECK(id2 != id);
    kill(c, SIGKILL);
    expect(s, IPC_EV_DISCONNECT);
    CHECK(ev.client == id2);
    waitpid(c, &wst, 0);

    /* a client whose server is gone gets IPC_ERR_LINK, not a hang */
    int co = ipc_connect("t1");
    CHECK(co >= 0);
    expect(s, IPC_EV_CONNECT);
    ipc_server_close(s);
    CHECK(ipc_send(co, 1, NULL, 0, NULL, 0) == IPC_ERR_LINK);
    ipc_close(co);

    /* timeout */
    s = ipc_server_open("t2");
    CHECK(ipc_server_wait(s, &ev, 20) == 0 && ev.kind == IPC_EV_TIMEOUT);
    ipc_server_close(s);
    rmdir(dir);
    return check_report("test_ipc");
}
