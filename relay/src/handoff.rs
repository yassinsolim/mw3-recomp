//! Zero-kick graceful restart handoff for mw2-relay:
//!
//! 1. **Socket handover (`systemd` File Descriptor Store, Linux/Unix):**
//!    On SIGTERM during `systemctl restart mw2-relay`, the running relay hands
//!    its bound UDP 3074 socket fd to systemd (`FDSTORE=1`, `FDNAME=udp` over
//!    `NOTIFY_SOCKET` via `SCM_RIGHTS`). The kernel keeps buffering incoming
//!    packets on that exact socket while the new binary starts (~15 ms), then
//!    passes the same fd via `LISTEN_FDS`/`LISTEN_FDNAMES`. Zero packets lost.
//! 2. **Atomic live state snapshot (`--handoff-file` / `MW2_RELAY_HANDOFF`):**
//!    Saves SipHash token keys, connected `GameCopy` entries, active
//!    `Directory` matchmaking listings/sequences, and `Stats` daily peaks into
//!    an atomic `0600` tmpfs file (`/run/mw2-relay/handoff.json`). The new
//!    process reads and immediately unlinks it (ignoring snapshots older than
//!    `MAX_AGE_MS`), restoring every connected player and active lobby without
//!    sending a single `Kind::Unknown` or dropping a single match.

use crate::protocol::SESSION_SIZE;
use serde_json::{Value, json};
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::net::SocketAddrV4;
use std::path::Path;
use std::time::{SystemTime, UNIX_EPOCH};

pub const VERSION: u32 = 1;
/// Ignore handoff snapshots older than 15 seconds (e.g. after a long stop or reboot).
pub const MAX_AGE_MS: u64 = 15_000;
const MAX_FUTURE_SKEW_MS: u64 = 5_000;
#[cfg(unix)]
const UDP_FD_NAME: &str = "udp";

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SavedCopy {
    pub address: SocketAddrV4,
    pub id: u64,
    pub token: u64,
    pub title: u32,
    pub version: u32,
    pub idle_ms: u64,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SavedListing {
    pub host: u64,
    pub sequence: u32,
    pub title: u32,
    pub version: u32,
    pub rtt: u16,
    pub session: [u8; SESSION_SIZE],
    pub open_public: u32,
    pub open_private: u32,
    pub filled_public: u32,
    pub filled_private: u32,
    pub attributes: Vec<(u32, u32)>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SavedGamePeaks {
    pub title: u32,
    pub peak_today: usize,
    pub peak_yesterday: usize,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SavedStats {
    pub day: i64,
    pub total_peak_today: usize,
    pub total_peak_yesterday: usize,
    pub games: Vec<SavedGamePeaks>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Snapshot {
    pub saved_at_ms: u64,
    pub keys: (u64, u64),
    pub copies: Vec<SavedCopy>,
    pub listings: Vec<SavedListing>,
    pub stats: Option<SavedStats>,
}

pub fn now_unix_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |d| u64::try_from(d.as_millis()).unwrap_or(u64::MAX))
}

fn hex_encode(bytes: &[u8]) -> String {
    let mut s = String::with_capacity(bytes.len() * 2);
    for &b in bytes {
        use std::fmt::Write as _;
        let _ = write!(&mut s, "{b:02x}");
    }
    s
}

fn hex_decode_session(text: &str) -> Option<[u8; SESSION_SIZE]> {
    if text.len() != SESSION_SIZE * 2 {
        return None;
    }
    let mut out = [0u8; SESSION_SIZE];
    for (i, slot) in out.iter_mut().enumerate() {
        *slot = u8::from_str_radix(&text[i * 2..i * 2 + 2], 16).ok()?;
    }
    Some(out)
}

pub fn encode(snapshot: &Snapshot) -> String {
    let copies: Vec<Value> = snapshot
        .copies
        .iter()
        .map(|c| {
            json!({
                "addr": c.address.to_string(),
                "id": c.id,
                "token": c.token,
                "title": c.title,
                "version": c.version,
                "idleMs": c.idle_ms,
            })
        })
        .collect();
    let listings: Vec<Value> = snapshot
        .listings
        .iter()
        .map(|l| {
            let attrs: Vec<[u32; 2]> = l.attributes.iter().map(|&(k, v)| [k, v]).collect();
            json!({
                "host": l.host,
                "seq": l.sequence,
                "title": l.title,
                "version": l.version,
                "rtt": l.rtt,
                "session": hex_encode(&l.session),
                "openPublic": l.open_public,
                "openPrivate": l.open_private,
                "filledPublic": l.filled_public,
                "filledPrivate": l.filled_private,
                "attributes": attrs,
            })
        })
        .collect();
    let stats = snapshot.stats.as_ref().map(|s| {
        let games: Vec<Value> = s
            .games
            .iter()
            .map(|g| {
                json!({
                    "title": g.title,
                    "peakToday": g.peak_today,
                    "peakYesterday": g.peak_yesterday,
                })
            })
            .collect();
        json!({
            "day": s.day,
            "totalPeakToday": s.total_peak_today,
            "totalPeakYesterday": s.total_peak_yesterday,
            "games": games,
        })
    });
    json!({
        "v": VERSION,
        "savedAtMs": snapshot.saved_at_ms,
        "keys": [snapshot.keys.0, snapshot.keys.1],
        "copies": copies,
        "listings": listings,
        "stats": stats,
    })
    .to_string()
}

pub fn decode(text: &str, now_ms: u64) -> Option<Snapshot> {
    let root: Value = serde_json::from_str(text).ok()?;
    if root.get("v")?.as_u64()? != u64::from(VERSION) {
        return None;
    }
    let saved_at_ms = root.get("savedAtMs")?.as_u64()?;
    if saved_at_ms > now_ms.saturating_add(MAX_FUTURE_SKEW_MS) {
        return None;
    }
    if now_ms.saturating_sub(saved_at_ms) > MAX_AGE_MS {
        return None;
    }
    let keys_arr = root.get("keys")?.as_array()?;
    if keys_arr.len() != 2 {
        return None;
    }
    let keys = (keys_arr[0].as_u64()?, keys_arr[1].as_u64()?);

    let mut copies = Vec::new();
    for item in root.get("copies")?.as_array()? {
        let address: SocketAddrV4 = item.get("addr")?.as_str()?.parse().ok()?;
        let id = item.get("id")?.as_u64()?;
        let token = item.get("token")?.as_u64()?;
        let title = u32::try_from(item.get("title")?.as_u64()?).ok()?;
        let version = u32::try_from(item.get("version")?.as_u64()?).ok()?;
        let idle_ms = item.get("idleMs")?.as_u64()?;
        copies.push(SavedCopy { address, id, token, title, version, idle_ms });
    }

    let mut listings = Vec::new();
    for item in root.get("listings")?.as_array()? {
        let host = item.get("host")?.as_u64()?;
        let sequence = u32::try_from(item.get("seq")?.as_u64()?).ok()?;
        let title = u32::try_from(item.get("title")?.as_u64()?).ok()?;
        let version = u32::try_from(item.get("version")?.as_u64()?).ok()?;
        let rtt = u16::try_from(item.get("rtt")?.as_u64()?).ok()?;
        let session = hex_decode_session(item.get("session")?.as_str()?)?;
        let open_public = u32::try_from(item.get("openPublic")?.as_u64()?).ok()?;
        let open_private = u32::try_from(item.get("openPrivate")?.as_u64()?).ok()?;
        let filled_public = u32::try_from(item.get("filledPublic")?.as_u64()?).ok()?;
        let filled_private = u32::try_from(item.get("filledPrivate")?.as_u64()?).ok()?;
        let mut attributes = Vec::new();
        for pair in item.get("attributes")?.as_array()? {
            let p = pair.as_array()?;
            if p.len() != 2 {
                return None;
            }
            attributes.push((u32::try_from(p[0].as_u64()?).ok()?, u32::try_from(p[1].as_u64()?).ok()?));
        }
        listings.push(SavedListing {
            host,
            sequence,
            title,
            version,
            rtt,
            session,
            open_public,
            open_private,
            filled_public,
            filled_private,
            attributes,
        });
    }

    let stats = match root.get("stats") {
        Some(Value::Object(obj)) => {
            let day = obj.get("day")?.as_i64()?;
            let total_peak_today = usize::try_from(obj.get("totalPeakToday")?.as_u64()?).ok()?;
            let total_peak_yesterday = usize::try_from(obj.get("totalPeakYesterday")?.as_u64()?).ok()?;
            let mut games = Vec::new();
            for g in obj.get("games")?.as_array()? {
                games.push(SavedGamePeaks {
                    title: u32::try_from(g.get("title")?.as_u64()?).ok()?,
                    peak_today: usize::try_from(g.get("peakToday")?.as_u64()?).ok()?,
                    peak_yesterday: usize::try_from(g.get("peakYesterday")?.as_u64()?).ok()?,
                });
            }
            Some(SavedStats { day, total_peak_today, total_peak_yesterday, games })
        }
        _ => None,
    };

    Some(Snapshot { saved_at_ms, keys, copies, listings, stats })
}

/// Atomically writes `snapshot` to `path` (`0600` on Unix) via `<path>.tmp`.
pub fn save_file(path: &Path, snapshot: &Snapshot) -> Result<(), String> {
    let encoded = encode(snapshot);
    let tmp = path.with_extension("tmp");
    let mut opts = OpenOptions::new();
    opts.create(true).write(true).truncate(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        opts.mode(0o600);
    }
    let mut file = opts.open(&tmp).map_err(|e| format!("cannot create {}: {e}", tmp.display()))?;
    file.write_all(encoded.as_bytes())
        .and_then(|()| file.sync_all())
        .map_err(|e| format!("cannot write {}: {e}", tmp.display()))?;
    drop(file);
    fs::rename(&tmp, path).map_err(|e| format!("cannot move {} to {}: {e}", tmp.display(), path.display()))
}

/// Loads `path` and immediately removes it so a stale snapshot never survives
/// a crash or full stop. Returns `None` if missing, stale, or malformed.
pub fn load_and_remove(path: &Path, now_ms: u64) -> Option<Snapshot> {
    let text = fs::read_to_string(path).ok()?;
    let _ = fs::remove_file(path);
    decode(&text, now_ms)
}

#[cfg(unix)]
mod systemd {
    use super::UDP_FD_NAME;
    use std::env;
    use std::net::UdpSocket;
    use std::os::fd::{AsRawFd, FromRawFd, RawFd};

    fn notify_send(payload: &[u8], fds: &[RawFd]) -> Result<(), String> {
        let Some(addr_str) = env::var_os("NOTIFY_SOCKET") else {
            return Ok(());
        };
        let bytes = std::os::unix::ffi::OsStrExt::as_bytes(addr_str.as_os_str());
        if bytes.is_empty() {
            return Ok(());
        }
        // SAFETY: standard POSIX AF_UNIX SOCK_DGRAM sendmsg with optional SCM_RIGHTS.
        unsafe {
            let sock = libc::socket(libc::AF_UNIX, libc::SOCK_DGRAM | libc::SOCK_CLOEXEC, 0);
            if sock < 0 {
                return Err(format!("socket(AF_UNIX): {}", std::io::Error::last_os_error()));
            }
            let mut sa: libc::sockaddr_un = std::mem::zeroed();
            sa.sun_family = libc::AF_UNIX as libc::sa_family_t;
            let max_len = sa.sun_path.len();
            if bytes.len() >= max_len {
                libc::close(sock);
                return Err("NOTIFY_SOCKET path too long".into());
            }
            let sun_len = if bytes[0] == b'@' {
                sa.sun_path[0] = 0;
                for (i, &b) in bytes[1..].iter().enumerate() {
                    sa.sun_path[1 + i] = b as libc::c_char;
                }
                std::mem::offset_of!(libc::sockaddr_un, sun_path) + bytes.len()
            } else {
                for (i, &b) in bytes.iter().enumerate() {
                    sa.sun_path[i] = b as libc::c_char;
                }
                std::mem::offset_of!(libc::sockaddr_un, sun_path) + bytes.len() + 1
            };

            let mut iov = libc::iovec {
                iov_base: payload.as_ptr() as *mut libc::c_void,
                iov_len: payload.len(),
            };
            let mut msg: libc::msghdr = std::mem::zeroed();
            msg.msg_name = (&mut sa as *mut libc::sockaddr_un).cast();
            msg.msg_namelen = sun_len as libc::socklen_t;
            msg.msg_iov = &mut iov;
            msg.msg_iovlen = 1;

            let mut cmsg_buf = [0u8; 64];
            if !fds.is_empty() {
                let data_len = std::mem::size_of_val(fds);
                let space = libc::CMSG_SPACE(data_len as u32) as usize;
                assert!(space <= cmsg_buf.len());
                msg.msg_control = cmsg_buf.as_mut_ptr().cast();
                msg.msg_controllen = space as _;
                let cmsg = libc::CMSG_FIRSTHDR(&msg);
                (*cmsg).cmsg_level = libc::SOL_SOCKET;
                (*cmsg).cmsg_type = libc::SCM_RIGHTS;
                (*cmsg).cmsg_len = libc::CMSG_LEN(data_len as u32) as _;
                std::ptr::copy_nonoverlapping(fds.as_ptr().cast::<u8>(), libc::CMSG_DATA(cmsg), data_len);
            }

            let sent = libc::sendmsg(sock, &msg, libc::MSG_NOSIGNAL);
            let err = std::io::Error::last_os_error();
            libc::close(sock);
            if sent < 0 {
                return Err(format!("sendmsg(NOTIFY_SOCKET): {err}"));
            }
            Ok(())
        }
    }

    pub fn notify_ready() {
        let _ = notify_send(b"READY=1\n", &[]);
    }

    pub fn store_udp_socket(socket: &UdpSocket) -> Result<bool, String> {
        if env::var_os("NOTIFY_SOCKET").is_none() {
            return Ok(false);
        }
        let msg = format!("FDSTORE=1\nFDNAME={UDP_FD_NAME}\n");
        notify_send(msg.as_bytes(), &[socket.as_raw_fd()])?;
        Ok(true)
    }

    pub fn adopt_udp_socket() -> Option<UdpSocket> {
        let pid: u32 = env::var("LISTEN_PID").ok()?.parse().ok()?;
        if pid != std::process::id() {
            return None;
        }
        let count: usize = env::var("LISTEN_FDS").ok()?.parse().ok()?;
        if count == 0 {
            return None;
        }
        let names = env::var("LISTEN_FDNAMES").unwrap_or_default();
        let chosen = if names.is_empty() {
            Some(0)
        } else {
            names.split(':').take(count).position(|n| n == UDP_FD_NAME)
        }?;
        let fd = (3 + chosen) as RawFd;
        // Mark CLOEXEC on adopted fd and drop it from systemd's store so a
        // subsequent stop/crash does not keep an obsolete copy.
        // SAFETY: fd came from systemd LISTEN_FDS for our PID.
        unsafe {
            let flags = libc::fcntl(fd, libc::F_GETFD);
            if flags >= 0 {
                let _ = libc::fcntl(fd, libc::F_SETFD, flags | libc::FD_CLOEXEC);
            }
        }
        let remove = format!("FDSTOREREMOVE=1\nFDNAME={UDP_FD_NAME}\n");
        let _ = notify_send(remove.as_bytes(), &[]);
        // SAFETY: fd is an open AF_INET SOCK_DGRAM socket passed exclusively to us.
        Some(unsafe { UdpSocket::from_raw_fd(fd) })
    }
}

#[cfg(not(unix))]
mod systemd {
    use std::net::UdpSocket;
    pub fn notify_ready() {}
    pub fn store_udp_socket(_socket: &UdpSocket) -> Result<bool, String> {
        Ok(false)
    }
    pub fn adopt_udp_socket() -> Option<UdpSocket> {
        None
    }
}

pub use systemd::{adopt_udp_socket, notify_ready, store_udp_socket};

#[cfg(test)]
mod tests {
    use super::*;
    use crate::limits::Rate;
    use crate::protocol::*;
    use crate::relay::{Limits, Playlists, Relay};
    use crate::stats::Stats;
    use std::net::{Ipv4Addr, SocketAddr, UdpSocket};
    use std::time::{Duration, Instant};
    use zerocopy::{FromBytes, IntoBytes};

    fn test_limits() -> Limits {
        Limits {
            password: String::new(),
            most: 32,
            per_address: 8,
            sessions_per_address: 4,
            payload: LARGEST_PAYLOAD,
            copy: Rate::of(1000),
            all: Rate::of(20000),
        }
    }

    fn make_packet(kind: Kind, peer: u64, token: u64, body: &[u8]) -> Vec<u8> {
        let header = Header {
            magic: Be32::new(MAGIC),
            kind: kind as u8,
            pad: [0; 3],
            peer: Be64::new(peer),
            token: Be64::new(token),
        };
        let mut out = Vec::with_capacity(size_of::<Header>() + body.len());
        out.extend_from_slice(header.as_bytes());
        out.extend_from_slice(body);
        out
    }

    fn recv_header(sock: &UdpSocket) -> (Header, Vec<u8>) {
        let mut buf = [0u8; LARGEST];
        let (n, _) = sock.recv_from(&mut buf).expect("expected UDP packet");
        let (hdr, body) = Header::read_from_prefix(&buf[..n]).expect("valid relay header");
        (hdr, body.to_vec())
    }

    fn join(relay: &mut Relay, client: &UdpSocket, title: u32, version: u32) -> (u64, u64) {
        let addr = match client.local_addr().unwrap() {
            SocketAddr::V4(v4) => v4,
            _ => unreachable!(),
        };
        let hello = Hello {
            protocol: Be16::new(PROTOCOL),
            pad: [0; 2],
            title: Be32::new(title),
            version: Be32::new(version),
            password: [0; 64],
        };
        relay.heard(&make_packet(Kind::Hello, 0, 0, hello.as_bytes()), addr);
        let (ch, _) = recv_header(client);
        assert_eq!(ch.kind, Kind::Challenge as u8);
        let token = ch.token.get();

        relay.heard(&make_packet(Kind::Hello, 0, token, hello.as_bytes()), addr);
        let (wel, _) = recv_header(client);
        assert_eq!(wel.kind, Kind::Welcome as u8);
        (wel.peer.get(), token)
    }

    #[test]
    fn handoff_preserves_live_peers_lobbies_and_peaks_without_kicking() {
        let title = 0x415608CB; // MW3
        let version = 1;

        let s1 = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).unwrap();
        let mut r1 = Relay::new(s1.try_clone().unwrap(), test_limits(), Playlists::default());

        let alice = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).unwrap();
        let bob = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).unwrap();
        let carol = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).unwrap();
        for c in [&alice, &bob, &carol] {
            c.set_read_timeout(Some(Duration::from_secs(2))).unwrap();
        }
        let alice_addr = match alice.local_addr().unwrap() {
            SocketAddr::V4(v4) => v4,
            _ => unreachable!(),
        };
        let carol_addr = match carol.local_addr().unwrap() {
            SocketAddr::V4(v4) => v4,
            _ => unreachable!(),
        };

        let (alice_id, alice_tok) = join(&mut r1, &alice, title, version);
        let (bob_id, _bob_tok) = join(&mut r1, &bob, title, version);
        let (_carol_id, carol_tok) = join(&mut r1, &carol, title, version);

        // Alice advertises an open lobby (sequence 7) before restart.
        let mut adv_body = Vec::new();
        let adv = Advert {
            sequence: Be32::new(7),
            rtt: Be16::new(12),
            open: 1,
            attributes: 1,
            session: [0xAB; SESSION_SIZE],
            open_public: Be32::new(6),
            open_private: Be32::new(0),
            filled_public: Be32::new(2),
            filled_private: Be32::new(0),
        };
        adv_body.extend_from_slice(adv.as_bytes());
        adv_body.extend_from_slice(Attribute { id: Be32::new(0x0006), value: Be32::new(2) }.as_bytes());
        r1.heard(&make_packet(Kind::Advertise, 0, alice_tok, &adv_body), alice_addr);

        let mut stats1 = Stats::new(Duration::from_secs(30));
        r1.sample(&mut stats1, 1_798_836_000);

        // Save handoff snapshot & drop Relay 1 (simulating SIGTERM during upgrade).
        let now = Instant::now();
        let (keys, copies, listings) = r1.export_handoff(now);
        assert_eq!(copies.len(), 3);
        assert_eq!(listings.len(), 1);
        let path = std::env::temp_dir().join(format!("mw2-relay-handoff-test-{}.json", std::process::id()));
        let saved_ms = now_unix_ms();
        let snap = Snapshot {
            saved_at_ms: saved_ms,
            keys,
            copies,
            listings,
            stats: Some(stats1.export_peaks()),
        };
        save_file(&path, &snap).unwrap();
        drop(r1);

        // Boot Relay 2, load & unlink handoff snapshot.
        let loaded = load_and_remove(&path, saved_ms + 25).expect("fresh snapshot loads");
        assert!(!path.exists(), "handoff file must be unlinked after load");

        let s2 = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).unwrap();
        let mut r2 = Relay::new(s2.try_clone().unwrap(), test_limits(), Playlists::default());
        let (rc, rl) = r2.import_handoff(loaded.keys, &loaded.copies, &loaded.listings, Instant::now());
        assert_eq!((rc, rl), (3, 1));

        let mut stats2 = Stats::new(Duration::from_secs(30));
        stats2.import_peaks(loaded.stats.as_ref().unwrap());
        assert_eq!(stats2.export_peaks().total_peak_today, 3);

        // 1) Alice immediately sends a gameplay packet to Bob with her OLD token & ID:
        //    Bob must receive it on the very first try (zero Kind::Unknown, zero reconnect!).
        let payload = b"zero-kick-match-tick";
        r2.heard(&make_packet(Kind::To, bob_id, alice_tok, payload), alice_addr);
        let (got_hdr, got_body) = recv_header(&bob);
        assert_eq!(got_hdr.kind, Kind::From as u8);
        assert_eq!(got_hdr.peer.get(), alice_id);
        assert_eq!(got_body.as_slice(), payload);

        // 2) Carol immediately searches for lobbies without Alice re-advertising:
        //    Alice's preserved session is returned right away.
        let search = Search { search: Be32::new(42), room: Be32::new(1), most: Be16::new(8), wants: Be16::new(0) };
        r2.heard(&make_packet(Kind::Search, 0, carol_tok, search.as_bytes()), carol_addr);
        let (res_hdr, res_body) = recv_header(&carol);
        assert_eq!(res_hdr.kind, Kind::Results as u8);
        let (results, rest) = ResultsPage::read_from_prefix(&res_body).unwrap();
        assert_eq!(results.search.get(), 42);
        assert_eq!(results.count.get(), 1);
        let (entry, _) = Found::read_from_prefix(rest).unwrap();
        assert_eq!(entry.host.get(), alice_id);
        assert_eq!(entry.session, [0xAB; SESSION_SIZE]);
    }

    #[test]
    fn stale_or_corrupt_handoff_is_ignored_cleanly() {
        let now_ms = 2_000_000_000_000u64;
        let snap = Snapshot {
            saved_at_ms: now_ms - MAX_AGE_MS - 1,
            keys: (1, 2),
            copies: Vec::new(),
            listings: Vec::new(),
            stats: None,
        };
        let encoded = encode(&snap);
        assert!(decode(&encoded, now_ms).is_none(), "stale snapshot must be rejected");
        assert!(decode("{not valid json", now_ms).is_none(), "corrupt snapshot must be rejected");
        assert!(
            decode(&encode(&Snapshot { saved_at_ms: now_ms - 500, ..snap }), now_ms).is_some(),
            "recent snapshot must load"
        );
    }
}
