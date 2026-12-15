/* Declarations for the syntax check only (unverified: QNX docs pages not
 * reachable; shaped like the BSD BPF interface io-sock provides, as used by
 * working QNX 8.0 code). */
#ifndef APICHECK_NET_BPF_H
#define APICHECK_NET_BPF_H
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/time.h>

struct bpf_insn {
    uint16_t code;
    uint8_t jt;
    uint8_t jf;
    uint32_t k;
};
struct bpf_program {
    unsigned bf_len;
    struct bpf_insn *bf_insns;
};
struct bpf_hdr {
    struct timeval bh_tstamp;
    uint32_t bh_caplen;
    uint32_t bh_datalen;
    uint16_t bh_hdrlen;
};
#define BPF_ALIGNMENT sizeof(long)
#define BPF_WORDALIGN(x) (((x) + (BPF_ALIGNMENT - 1)) & ~(BPF_ALIGNMENT - 1))
#define BPF_LD 0x00
#define BPF_H 0x08
#define BPF_ABS 0x20
#define BPF_JMP 0x05
#define BPF_JEQ 0x10
#define BPF_K 0x00
#define BPF_RET 0x06
#define BPF_STMT(code, k) { (uint16_t)(code), 0, 0, k }
#define BPF_JUMP(code, k, jt, jf) { (uint16_t)(code), jt, jf, k }
#define BIOCPROMISC _IO('B', 105)
#define BIOCGBLEN _IOR('B', 102, unsigned)
#define BIOCSBLEN _IOWR('B', 102, unsigned)
#define BIOCSETF _IOW('B', 103, struct bpf_program)
#define BIOCSETIF _IOW('B', 108, struct ifreq)
#define BIOCSRTIMEOUT _IOW('B', 109, struct timeval)
#define BIOCIMMEDIATE _IOW('B', 112, unsigned)
#define BIOCSHDRCMPLT _IOW('B', 117, unsigned)
#endif
