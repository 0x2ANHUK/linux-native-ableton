// ALSA MIDI device-change filter for AbletonLive12.
//
// Live's ALSA backend (reader loop at 0x2db2d60) listens to the sequencer's
// System:Announce port and, on any PORT_START/EXIT/CHANGE from another client,
// closes every MIDI device, re-enumerates and reopens them (logged as
// "MidiDeviceManager: Start CloseAllActivatedDevices"). Reopening deletes and
// recreates Live's own ports. Live ignores announcements about its own client,
// but not about another Live: with two instances running, each one's reopen
// makes the other reopen, about every 2 s, for as long as both run. Every
// reopen drops incoming MIDI and unsubscribes the inputs, so notes to
// instruments and plug-ins cut out and hang.
//
// This drops announcements about ports of other "Ableton Live" clients before
// Live sees them. Real hardware and other applications still trigger rescans.
//
// Port numbers with gaps (issue #10): Live lists a client's ports by asking for
// port 0 .. num_ports-1 (12.4.7 0x2db128a, 12.4.16 0x2e30cda, 11.3.43 0x2625472), and
// the first number that does not exist makes it drop the whole device list, so
// Settings shows only the computer keyboard. The kernel numbers a card's rawmidi devices 32 apart
// (seq_midi.c: device * 32 + subdevice): an RME RayDAT or AES32 has ports 0 and 32,
// and so does any USB device with two MIDI interfaces. For Live's calls, a client's
// port count is its highest port number + 1, and a missing number reads as a port
// with no capabilities, which Live skips. Live keeps the loop index as the port
// address, so it then equals the real port number. Inactive ports (MIDI 2.0
// groups not in use) count too; LIVE_MIDI_INACTIVE_PORTS=0 leaves them out of the
// search for the highest number.
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <link.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <QDateTime>
#include <QHash>
#include <QString>

void menufixTrace(const char *fmt, int a = 0, int b = 0, int c = 0);
void *nextSymbol(const char *name, const char *version); // embedded.cpp

namespace {

// Client names, remembered so a CLIENT_EXIT/PORT_EXIT of a client that is
// already gone can still be classified.
QHash<int, bool> otherLive;

bool isOtherLive(snd_seq_t *seq, int client)
{
    if (client == snd_seq_client_id(seq))
        return false;
    snd_seq_client_info_t *info;
    snd_seq_client_info_alloca(&info);
    if (snd_seq_get_any_client_info(seq, client, info) == 0)
        otherLive[client] = QString::fromUtf8(snd_seq_client_info_get_name(info)).startsWith("Ableton Live");
    return otherLive.value(client);
}

bool isOtherLiveAnnouncement(snd_seq_t *seq, const snd_seq_event_t *ev)
{
    if (ev->source.client != SND_SEQ_CLIENT_SYSTEM || ev->source.port != SND_SEQ_PORT_SYSTEM_ANNOUNCE)
        return false;
    switch (ev->type) {
    case SND_SEQ_EVENT_CLIENT_START:
    case SND_SEQ_EVENT_CLIENT_EXIT:
    case SND_SEQ_EVENT_CLIENT_CHANGE:
    case SND_SEQ_EVENT_PORT_START:
    case SND_SEQ_EVENT_PORT_EXIT:
    case SND_SEQ_EVENT_PORT_CHANGE:
        return isOtherLive(seq, ev->data.addr.client);
    case SND_SEQ_EVENT_PORT_SUBSCRIBED:
    case SND_SEQ_EVENT_PORT_UNSUBSCRIBED:
        return isOtherLive(seq, ev->data.connect.sender.client) || isOtherLive(seq, ev->data.connect.dest.client);
    }
    return false;
}

// MENUFIX_DEBUG: name the client behind every port change Live reopens its
// MIDI devices for (each reopen drops MIDI for a moment).
void traceRescanTrigger(snd_seq_t *seq, const snd_seq_event_t *ev)
{
    if (!getenv("MENUFIX_DEBUG") || ev->source.client != SND_SEQ_CLIENT_SYSTEM
        || ev->source.port != SND_SEQ_PORT_SYSTEM_ANNOUNCE || ev->type < SND_SEQ_EVENT_PORT_START
        || ev->type > SND_SEQ_EVENT_PORT_CHANGE || ev->data.addr.client == snd_seq_client_id(seq))
        return;
    snd_seq_client_info_t *info;
    snd_seq_client_info_alloca(&info);
    const QString name = snd_seq_get_any_client_info(seq, ev->data.addr.client, info) == 0
                             ? QString::fromUtf8(snd_seq_client_info_get_name(info))
                             : QStringLiteral("(gone)");
    const QByteArray line = QStringLiteral("alsamidi: %1 port %2 %3:%4 \"%5\" -> Live reopens MIDI devices\n")
                                .arg(QDateTime::currentDateTime().toString("HH:mm:ss.zzz"))
                                .arg(ev->type == SND_SEQ_EVENT_PORT_START ? "start" : ev->type == SND_SEQ_EVENT_PORT_EXIT ? "exit" : "change")
                                .arg(ev->data.addr.client)
                                .arg(ev->data.addr.port)
                                .arg(name)
                                .toUtf8();
    if (FILE *f = fopen(getenv("MENUFIX_DEBUG"), "a")) {
        fputs(line.constData(), f);
        fclose(f);
    }
}

} // namespace

// Live's reference is versioned ALSA_0.9; shim/qt5.map gives this definition
// that version. Live opens the sequencer non-blocking, so the real call
// returns -EAGAIN once the queue is empty.
extern "C" int snd_seq_event_input(snd_seq_t *seq, snd_seq_event_t **ev)
{
    using InputFn = int (*)(snd_seq_t *, snd_seq_event_t **);
    static auto real = reinterpret_cast<InputFn>(nextSymbol("snd_seq_event_input", "ALSA_0.9"));
    for (;;) {
        const int result = real(seq, ev);
        if (result < 0 || !*ev)
            return result;
        if (!isOtherLiveAnnouncement(seq, *ev)) {
            traceRescanTrigger(seq, *ev);
            return result;
        }
        static int dropped = 0;
        if (++dropped <= 5)
            menufixTrace("alsamidi: ignored announcement %d about client %d\n", (*ev)->type, (*ev)->data.addr.client);
    }
}

#ifndef SND_SEQ_PORT_CAP_INACTIVE // alsa-lib before 1.2.10
#define SND_SEQ_PORT_CAP_INACTIVE (1 << 8)
#endif

namespace {

bool fromLive(const void *returnAddress)
{
    Dl_info info;
    link_map *map = nullptr;
    if (!dladdr1(returnAddress, &info, reinterpret_cast<void **>(&map), RTLD_DL_LINKMAP) || !map)
        return false;
    return map->l_name == nullptr || map->l_name[0] == '\0'; // the main program
}

// The sequencer and client of Live's enumeration on this thread, and the client's
// port limit (highest port number + 1).
thread_local snd_seq_t *enumSeq;
thread_local int enumClient = -1;
thread_local int enumLimit;

bool findInactivePorts()
{
    static const bool enabled = [] {
        const char *off = getenv("LIVE_MIDI_INACTIVE_PORTS");
        return !(off && !strcmp(off, "0"));
    }();
    return enabled;
}

int portLimit(snd_seq_t *seq, int client)
{
    snd_seq_port_info_t *port;
    snd_seq_port_info_alloca(&port);
    snd_seq_port_info_set_client(port, client);
    snd_seq_port_info_set_port(port, -1);
    int limit = 0;
    for (;;) {
        // The kernel skips inactive ports (MIDI 2.0 groups not in use) unless the query asks for
        // them, but num_ports counts them. Each answer overwrites the capability, so set it again.
        if (findInactivePorts())
            snd_seq_port_info_set_capability(port, SND_SEQ_PORT_CAP_INACTIVE);
        if (snd_seq_query_next_port(seq, port) != 0)
            return limit;
        limit = snd_seq_port_info_get_port(port) + 1;
    }
}

} // namespace

// Versions: ALSA_0.9 (shim/qt5.map).
extern "C" int snd_seq_query_next_client(snd_seq_t *seq, snd_seq_client_info_t *info)
{
    using Fn = int (*)(snd_seq_t *, snd_seq_client_info_t *);
    static auto real = reinterpret_cast<Fn>(nextSymbol("snd_seq_query_next_client", "ALSA_0.9"));
    const int result = real(seq, info);
    if (fromLive(__builtin_return_address(0))) {
        enumSeq = result == 0 ? seq : nullptr;
        enumClient = result == 0 ? snd_seq_client_info_get_client(info) : -1;
        enumLimit = 0;
    }
    return result;
}

extern "C" int snd_seq_client_info_get_num_ports(const snd_seq_client_info_t *info)
{
    using Fn = int (*)(const snd_seq_client_info_t *);
    static auto real = reinterpret_cast<Fn>(nextSymbol("snd_seq_client_info_get_num_ports", "ALSA_0.9"));
    const int count = real(info);
    if (!enumSeq || snd_seq_client_info_get_client(info) != enumClient || !fromLive(__builtin_return_address(0)))
        return count;
    enumLimit = portLimit(enumSeq, enumClient);
    if (enumLimit > count) {
        static int traced = 0;
        if (++traced <= 8)
            menufixTrace("alsamidi: client %d has %d ports numbered up to %d\n", enumClient, count, enumLimit - 1);
        return enumLimit;
    }
    return count;
}

extern "C" int snd_seq_get_any_port_info(snd_seq_t *seq, int client, int port, snd_seq_port_info_t *info)
{
    using Fn = int (*)(snd_seq_t *, int, int, snd_seq_port_info_t *);
    static auto real = reinterpret_cast<Fn>(nextSymbol("snd_seq_get_any_port_info", "ALSA_0.9"));
    const int result = real(seq, client, port, info);
    if (result != -ENOENT || seq != enumSeq || client != enumClient || port >= enumLimit
        || !fromLive(__builtin_return_address(0)))
        return result;
    // A failed call leaves the previous port's name and capabilities in info.
    memset(info, 0, snd_seq_port_info_sizeof());
    snd_seq_port_info_set_client(info, client);
    snd_seq_port_info_set_port(info, port);
    return 0; // no capabilities: Live skips it
}
