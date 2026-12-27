#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/urid/urid.h>

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SIMPLE_LV2_URI "https://github.com/nonameentername/godot-lv2-host/simple_plugin"

enum PortIndex {
    PORT_MIDI_IN = 0,
    PORT_GAIN = 1,
    PORT_OUT_L = 2,
    PORT_OUT_R = 3,
};

typedef struct SimpleLv2Plugin {
    const LV2_Atom_Sequence *midi_in;
    const float *gain;
    float *out_l;
    float *out_r;

    LV2_URID midi_event_urid;
    double sample_rate;
    double phase;
    int32_t active_note;
    double note_freq;
} SimpleLv2Plugin;

static LV2_Handle instantiate(const LV2_Descriptor *descriptor, double rate, const char *bundle_path,
                              const LV2_Feature *const *features) {
    (void)descriptor;
    (void)bundle_path;

    const LV2_URID_Map *map = NULL;
    for (int i = 0; features && features[i]; ++i) {
        if (strcmp(features[i]->URI, LV2_URID__map) == 0) {
            map = (const LV2_URID_Map *)features[i]->data;
        }
    }
    if (!map) {
        return NULL;
    }

    SimpleLv2Plugin *self = (SimpleLv2Plugin *)calloc(1, sizeof(SimpleLv2Plugin));
    if (!self) {
        return NULL;
    }
    self->midi_event_urid = map->map(map->handle, LV2_MIDI__MidiEvent);
    self->sample_rate = rate > 0.0 ? rate : 48000.0;
    self->phase = 0.0;
    self->active_note = -1;
    self->note_freq = 440.0;
    return (LV2_Handle)self;
}

static void connect_port(LV2_Handle instance, uint32_t port, void *data) {
    SimpleLv2Plugin *self = (SimpleLv2Plugin *)instance;
    switch ((enum PortIndex)port) {
    case PORT_MIDI_IN:
        self->midi_in = (const LV2_Atom_Sequence *)data;
        break;
    case PORT_GAIN:
        self->gain = (const float *)data;
        break;
    case PORT_OUT_L:
        self->out_l = (float *)data;
        break;
    case PORT_OUT_R:
        self->out_r = (float *)data;
        break;
    }
}

static void activate(LV2_Handle instance) {
    SimpleLv2Plugin *self = (SimpleLv2Plugin *)instance;
    self->phase = 0.0;
    self->active_note = -1;
}

static void handle_midi(SimpleLv2Plugin *self, const uint8_t *msg, uint32_t size) {
    if (size < 2) {
        return;
    }
    const uint8_t status = msg[0] & 0xF0u;
    if (status == LV2_MIDI_MSG_NOTE_ON && size >= 3 && msg[2] > 0) {
        self->active_note = msg[1];
        self->note_freq = 440.0 * pow(2.0, ((double)msg[1] - 69.0) / 12.0);
    } else if (status == LV2_MIDI_MSG_NOTE_OFF || (status == LV2_MIDI_MSG_NOTE_ON && size >= 3 && msg[2] == 0)) {
        if (msg[1] == self->active_note) {
            self->active_note = -1;
        }
    }
}

static void render_range(SimpleLv2Plugin *self, uint32_t start, uint32_t end, float gain) {
    for (uint32_t i = start; i < end; ++i) {
        float sample = 0.0f;
        if (self->active_note >= 0 && self->sample_rate > 0.0) {
            sample = (float)(sin(2.0 * M_PI * self->phase) * (double)gain);
            self->phase += self->note_freq / self->sample_rate;
            if (self->phase >= 1.0) {
                self->phase -= 1.0;
            }
        }
        if (self->out_l) {
            self->out_l[i] = sample;
        }
        if (self->out_r) {
            self->out_r[i] = sample;
        }
    }
}

static void run(LV2_Handle instance, uint32_t n_samples) {
    SimpleLv2Plugin *self = (SimpleLv2Plugin *)instance;
    float gain = self->gain ? *self->gain : 0.25f;
    if (gain < 0.0f) {
        gain = 0.0f;
    }
    if (gain > 1.0f) {
        gain = 1.0f;
    }

    uint32_t offset = 0;
    if (self->midi_in) {
        LV2_ATOM_SEQUENCE_FOREACH(self->midi_in, ev) {
            uint32_t frame = (ev->time.frames < 0) ? 0u : (uint32_t)ev->time.frames;
            if (frame > n_samples) {
                frame = n_samples;
            }
            if (frame > offset) {
                render_range(self, offset, frame, gain);
                offset = frame;
            }
            if (ev->body.type == self->midi_event_urid) {
                handle_midi(self, (const uint8_t *)(ev + 1), ev->body.size);
            }
        }
    }

    if (offset < n_samples) {
        render_range(self, offset, n_samples, gain);
    }
}

static void deactivate(LV2_Handle instance) {
    (void)instance;
}

static void cleanup(LV2_Handle instance) {
    free(instance);
}

static const void *extension_data(const char *uri) {
    (void)uri;
    return NULL;
}

static const LV2_Descriptor kDescriptor = {
    SIMPLE_LV2_URI, instantiate, connect_port, activate, run, deactivate, cleanup, extension_data,
};

LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index) {
    return (index == 0u) ? &kDescriptor : NULL;
}
