// YM2612 (FM music chip) through ymfm, with a plain C interface for sound.c.
//
// The chip runs from the 68000 clock (~7.67 MHz) and makes one sample every 144 of its
// clocks (~53,267 Hz). Its two timers are counted here in the same units: each generated
// sample advances them by 144 clocks, so everything stays deterministic (no wall clock).
#include <cstring>
#include <vector>
#include "ymfm_opn.h"

namespace {

class Host : public ymfm::ymfm_interface {
public:
    int32_t timer[2] = {-1, -1};               // clocks left, -1 = stopped

    void ymfm_set_timer(uint32_t tnum, int32_t duration_in_clocks) override
    {
        timer[tnum & 1] = duration_in_clocks;
    }
    void advance(int32_t clocks)
    {
        for (int t = 0; t < 2; t++) {
            if (timer[t] < 0) continue;
            timer[t] -= clocks;
            if (timer[t] <= 0) {
                timer[t] = -1;
                m_engine->engine_timer_expired(t);   // re-arms itself through ymfm_set_timer
            }
        }
    }
};

Host           host;
ymfm::ym2612   chip(host);

}  // namespace

extern "C" {

void ym_reset(void)
{
    host.timer[0] = host.timer[1] = -1;
    chip.reset();
}

void ym_write(int port, unsigned char v)
{
    chip.write(port & 3, v);
}

unsigned char ym_read(int port)
{
    return chip.read(port & 3);
}

// One sample at the chip's own rate (input clock / 144). Left/right in about +-32768.
void ym_generate(int *left, int *right)
{
    ymfm::ym2612::output_data out;
    chip.generate(&out, 1);
    *left = out.data[0];
    *right = out.data[1];
    host.advance(144);
}

// Save states: the chip's own save/restore plus our two timer counters.
size_t ym_state_save(unsigned char *dst, size_t cap)
{
    std::vector<uint8_t> buf;
    ymfm::ymfm_saved_state st(buf, true);
    chip.save_restore(st);
    size_t n = buf.size() + sizeof host.timer;
    if (n <= cap) {
        std::memcpy(dst, host.timer, sizeof host.timer);
        std::memcpy(dst + sizeof host.timer, buf.data(), buf.size());
    }
    return n;
}

int ym_state_load(const unsigned char *src, size_t n)
{
    if (n < sizeof host.timer) return -1;
    std::memcpy(host.timer, src, sizeof host.timer);
    std::vector<uint8_t> buf(src + sizeof host.timer, src + n);
    ymfm::ymfm_saved_state st(buf, false);
    chip.save_restore(st);
    return 0;
}

}  // extern "C"
