// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// MIDI input for the Cardputer Zero build: an ALSA sequencer port "AcidZero" that subscribes to every MIDI source it can find
// (USB MIDI devices, rtpmidid, virtual ports), now and when they appear later. Events are handed to the callbacks on the reader thread.
#pragma once
#include <alsa/asoundlib.h>
#include <atomic>
#include <cstring>
#include <functional>
#include <thread>

namespace az {
class MidiIn {
public:
    // mpd: it came from an Akai MPD218
    std::function<void(int ch, int cc, int val, bool mpd)> onCC;
    std::function<void(int ch, int note, int vel, bool mpd)> onNote;     // vel 0 = note off
    std::function<void(bool here)> onMpd;                        // an MPD218 was plugged in or taken out
    std::function<void(bool start)> onStartStop;
    bool start() {
        if (snd_seq_open(&seq_, "default", SND_SEQ_OPEN_INPUT, 0) < 0) return false;
        snd_seq_set_client_name(seq_, "AcidZero");
        port_ = snd_seq_create_simple_port(seq_, "in", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE, SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
        if (port_ < 0) { snd_seq_close(seq_); seq_ = nullptr; return false; }
        snd_seq_connect_from(seq_, port_, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);     // tells us about new ports
        connectAll();
        run_ = true; th_ = std::thread([this] { loop(); });
        return true;
    }
    ~MidiIn() { run_ = false; if (th_.joinable()) th_.join(); if (seq_) snd_seq_close(seq_); }
private:
    snd_seq_t* seq_ = nullptr; int port_ = -1; std::atomic<bool> run_{false}; std::thread th_;
    bool mpd_[256] = {};          // which ALSA clients are MPD218s
    bool isMpd(int client) const { return client >= 0 && client < 256 && mpd_[client]; }
    void connectPort(int client, int port) {
        if (client == snd_seq_client_id(seq_) || client == SND_SEQ_CLIENT_SYSTEM || client == 14 /* Midi Through */) return;
        snd_seq_port_info_t* pi; snd_seq_port_info_alloca(&pi);
        if (snd_seq_get_any_port_info(seq_, client, port, pi) < 0) return;
        const unsigned want = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
        if ((snd_seq_port_info_get_capability(pi) & want) != want) return;
        snd_seq_client_info_t* ci; snd_seq_client_info_alloca(&ci);
        if (client >= 0 && client < 256) {
            mpd_[client] = snd_seq_get_any_client_info(seq_, client, ci) >= 0 && strstr(snd_seq_client_info_get_name(ci), "MPD218");
            if (mpd_[client] && onMpd) onMpd(true);
        }
        snd_seq_connect_from(seq_, port_, client, port);
    }
    void connectAll() {
        snd_seq_client_info_t* ci; snd_seq_port_info_t* pi; snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
        snd_seq_client_info_set_client(ci, -1);
        while (snd_seq_query_next_client(seq_, ci) >= 0) {
            int cl = snd_seq_client_info_get_client(ci);
            snd_seq_port_info_set_client(pi, cl); snd_seq_port_info_set_port(pi, -1);
            while (snd_seq_query_next_port(seq_, pi) >= 0) connectPort(cl, snd_seq_port_info_get_port(pi));
        }
    }
    void loop() {
        int n = snd_seq_poll_descriptors_count(seq_, POLLIN); std::vector<pollfd> fds(n);
        snd_seq_poll_descriptors(seq_, fds.data(), n, POLLIN);
        while (run_) {
            if (poll(fds.data(), n, 200) <= 0) continue;
            snd_seq_event_t* ev;
            while (snd_seq_event_input(seq_, &ev) >= 0 && ev) {
                switch (ev->type) {
                    case SND_SEQ_EVENT_PORT_START: connectPort(ev->data.addr.client, ev->data.addr.port); break;
                    case SND_SEQ_EVENT_PORT_EXIT:       // its number may go to another device next
                        if (isMpd(ev->data.addr.client)) { mpd_[ev->data.addr.client] = false; bool left = false; for (bool m : mpd_) left |= m; if (onMpd) onMpd(left); }
                        break;
                    case SND_SEQ_EVENT_CONTROLLER: if (onCC) onCC(ev->data.control.channel, ev->data.control.param, ev->data.control.value, isMpd(ev->source.client)); break;
                    case SND_SEQ_EVENT_NOTEON: if (onNote) onNote(ev->data.note.channel, ev->data.note.note, ev->data.note.velocity, isMpd(ev->source.client)); break;
                    case SND_SEQ_EVENT_NOTEOFF: if (onNote) onNote(ev->data.note.channel, ev->data.note.note, 0, isMpd(ev->source.client)); break;
                    case SND_SEQ_EVENT_START: if (onStartStop) onStartStop(true); break;
                    case SND_SEQ_EVENT_STOP: if (onStartStop) onStartStop(false); break;
                }
                if (snd_seq_event_input_pending(seq_, 0) <= 0) break;
            }
        }
    }
};
}  // namespace az
