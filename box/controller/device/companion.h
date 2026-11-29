// Include from your App event handler. This example uses public SDK APIs only.
#pragma once
#include <resona/platform.h>
inline bool creator_controller_event(const resona_platform *p, const resona_app_event *ev, float &value) {
    if (!p || !ev || !p->midi_send) return false;
    if (ev->kind != RESONA_APP_EV_MIDI || ev->u.midi.len != 3 ||
        (ev->u.midi.port != RESONA_MIDI_USB && ev->u.midi.port != RESONA_MIDI_BLE)) return false;
    const uint8_t *d = ev->u.midi.data;
    if (!d) return false;
    if (d[0] != 0xb0 || (d[1] != 20 && d[1] != 21)) return false;
    if (d[1] == 20) value = d[2] / 127.0f;
    const uint8_t reply[3] = {0xb0, 20, static_cast<uint8_t>(value * 127.0f + 0.5f)};
    p->midi_send(ev->u.midi.port, reply, 3);
    return true;
}
