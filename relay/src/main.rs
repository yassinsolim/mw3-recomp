//! mw2-relay: the server players choose with the launcher's NETWORK SERVER.
//! Everyone of one title connected to the same relay sees each other's System
//! Link games and Xbox LIVE parties, and plays them through it: the relay hands
//! every packet on (protocol.rs), so the players need no open port and never
//! learn each other's address. It runs no match itself; whoever hosts one plays
//! in it. It also keeps the sessions they list for matchmaking (directory.rs),
//! and serves the playlists Find Game offers, and tells a copy that browses
//! them what the open ones are playing (lobbies.rs). It serves any title, each apart
//! from the others.
//!
//!   mw2-relay [--port N] [--public | --password TEXT] [--max N] [--per-address N]
//!             [--sessions-per-address N] [--rate N] [--total-rate N]
//!             [--max-payload N] [--playlists [TITLE=]FILE]... [--no-playlists]
//!             [--log-file FILE]
//!             [--status-port N] [--status-address ADDRESS]
//!             [--perf-port N --perf-db FILE [--perf-address ADDRESS]]
//!             [--stats-port N [--stats-address ADDRESS] [--stats-every SECONDS]]
//!
//! --port is the UDP port it listens on (3074), --password what a copy must
//! give to join (MW2_RELAY_PASSWORD in the environment, for a container).
//! --public says that there is none and anyone joins, which is also what no
//! password means; with a password it is a mistake, and the relay does not
//! start. --max is how many copies it takes at once (64), --per-address how
//! many of them from one IP address (16: players behind one router share
//! theirs), --sessions-per-address how many sessions those list (4; a copy
//! lists one). --rate is the packets a second it hands on for one copy (1000),
//! --total-rate for all of them (20000), --max-payload the bytes a packet may
//! carry after its header (2048); what is above is dropped, and logged, as
//! limits.rs has it. It keeps nothing but the copies it took in, each forgotten
//! when it leaves or goes quiet, with what they listed. It serves each title
//! the playlists of the release it was built from (playlists*.info beside
//! Cargo.toml, the files the games are built with), so a relay that is
//! updated gives every copy the newest, whatever release the copy is of.
//! --playlists is a file to serve instead, read once at the start: with
//! TITLE= (a title id in hexadecimal) to every copy of that title, without
//! it to every copy of a title no other --playlists names. --no-playlists
//! leaves out the release's: a title that then has no file is told so, and
//! each copy offers the playlists it was built with. It logs a line for each
//! copy that joins and
//! leaves, to the standard output and to --log-file if given, and stops on
//! SIGINT or SIGTERM. --status-port answers any TCP connection with what the
//! relay holds right now, as JSON, on --status-address: 127.0.0.1 unless told
//! otherwise, since it has no password. --perf-port takes the performance
//! reports of players who chose to send them (perf.rs, docs/perf-reports.md)
//! as HTTP on --perf-address, 127.0.0.1 unless told otherwise, and keeps them
//! in the file --perf-db names; MW2_RELAY_PERF_PORT and MW2_RELAY_PERF_DB in
//! the environment say the same, for a unit that a drop-in adds them to.
//! Reports that cannot be taken are a line of the log, never a relay that
//! does not start: the players come first. --stats-port answers GET /stats
//! with how many play each released game, counts sampled every --stats-every
//! seconds (30) and nothing else (stats.rs), as HTTP on --stats-address,
//! 127.0.0.1 unless told otherwise; MW2_RELAY_STATS_PORT says the same.

mod directory;
mod handoff;
mod limits;
mod lobbies;
mod log;
mod perf;
mod protocol;
mod relay;
mod stats;

use limits::Rate;
use log::log;
use protocol::*;
use relay::{Limits, Playlists, Relay};
use std::fs::{self, OpenOptions};
use std::io::{Read, Write};
use std::net::{Ipv4Addr, Shutdown, SocketAddr, TcpListener, UdpSocket};
use std::process::ExitCode;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// How long a wait for a packet lasts: how late a stop or a status answer can be.
const WAIT: Duration = Duration::from_millis(100);
/// The files --playlists may name: one for each title, and one for the others.
const MOST_PLAYLISTS: usize = 16;
/// The playlists of the release this relay was built from, by title: the
/// files each game is built with (the root CMakeLists.txt). Black Ops II's
/// Zombies list, playlists_bo2_zm.info, is not among them: a copy asks for
/// one file, its title's, and Zombies keeps the list it was built with.
const RELEASE_PLAYLISTS: &[(u32, &[u8])] = &[
    (0x415608CB, include_bytes!("../playlists_mw3.info")),
    (0x41560817, include_bytes!("../playlists.info")),
    (0x415607E6, include_bytes!("../playlists_cod4.info")),
    (0x41560914, include_bytes!("../playlists_aw.info")),
    (0x4156091D, include_bytes!("../playlists_bo3.info")),
    (0x4156081C, include_bytes!("../playlists_waw.info")),
    (0x41560855, include_bytes!("../playlists_bo1.info")),
    (0x415608FC, include_bytes!("../playlists_ghosts.info")),
    (0x415608C3, include_bytes!("../playlists_bo2.info")),
];
/// The least --max-payload: the longest Search, the longest packet of the
/// relay's own, fits.
const LEAST_PAYLOAD: usize = 512;

struct Options {
    port: u16,
    public: bool,
    password: String,
    most: usize,
    per_address: usize,
    sessions_per_address: usize,
    rate: u32,
    total_rate: u32,
    payload: usize,
    status_port: u16,
    status_address: Ipv4Addr,
    playlists: Vec<String>,
    release_playlists: bool,
    log_file: Option<String>,
    perf_port: u16,
    perf_address: Ipv4Addr,
    perf_db: String,
    stats_port: u16,
    stats_address: Ipv4Addr,
    stats_every: u64,
    handoff_file: Option<String>,
}

const USAGE: &str = "usage: mw2-relay [--port N] [--public | --password TEXT] [--max N] [--per-address N]
                 [--sessions-per-address N] [--rate N] [--total-rate N]
                 [--max-payload N] [--playlists [TITLE=]FILE]... [--no-playlists]
                 [--log-file FILE] [--handoff-file FILE]
                 [--status-port N] [--status-address ADDRESS]
                 [--perf-port N --perf-db FILE [--perf-address ADDRESS]]
                 [--stats-port N [--stats-address ADDRESS] [--stats-every SECONDS]]";

fn options() -> Option<Options> {
    let mut options = Options {
        port: DEFAULT_PORT,
        public: false,
        password: std::env::var("MW2_RELAY_PASSWORD").unwrap_or_default(),
        most: 64,
        per_address: 16,
        sessions_per_address: 4,
        rate: 1000,
        total_rate: 20000,
        payload: LARGEST_PAYLOAD,
        status_port: 0,
        status_address: Ipv4Addr::LOCALHOST,
        playlists: Vec::new(),
        release_playlists: true,
        log_file: None,
        perf_port: std::env::var("MW2_RELAY_PERF_PORT").ok().and_then(|port| port.parse().ok()).unwrap_or(0),
        perf_address: Ipv4Addr::LOCALHOST,
        perf_db: std::env::var("MW2_RELAY_PERF_DB").unwrap_or_default(),
        stats_port: std::env::var("MW2_RELAY_STATS_PORT").ok().and_then(|port| port.parse().ok()).unwrap_or(0),
        stats_address: Ipv4Addr::LOCALHOST,
        stats_every: stats::EVERY.as_secs(),
        handoff_file: std::env::var("MW2_RELAY_HANDOFF").ok().filter(|v| !v.is_empty()),
    };
    fn positive<Number: std::str::FromStr + Default + PartialEq>(value: &str) -> Option<Number> {
        value.parse().ok().filter(|number| *number != Number::default())
    }
    let mut arguments = std::env::args().skip(1);
    while let Some(option) = arguments.next() {
        if option == "--public" {
            options.public = true;
            continue;
        }
        if option == "--no-playlists" {
            options.release_playlists = false;
            continue;
        }
        let value = arguments.next()?;
        match option.as_str() {
            "--port" => options.port = positive(&value)?,
            "--password" => options.password = value,
            "--max" => options.most = positive(&value)?,
            "--per-address" => options.per_address = positive(&value)?,
            "--sessions-per-address" => options.sessions_per_address = positive(&value)?,
            "--rate" => options.rate = positive(&value)?,
            "--total-rate" => options.total_rate = positive(&value)?,
            "--max-payload" => {
                let most = LARGEST - size_of::<Header>();
                options.payload = value.parse().ok().filter(|payload| (LEAST_PAYLOAD..=most).contains(payload))?;
            }
            "--playlists" => options.playlists.push(value),
            "--log-file" => options.log_file = Some(value),
            "--handoff-file" => options.handoff_file = Some(value),
            "--status-port" => options.status_port = value.parse().ok()?,
            "--status-address" => options.status_address = value.parse().ok()?,
            "--perf-port" => options.perf_port = value.parse().ok()?,
            "--perf-address" => options.perf_address = value.parse().ok()?,
            "--perf-db" => options.perf_db = value,
            "--stats-port" => options.stats_port = value.parse().ok()?,
            "--stats-address" => options.stats_address = value.parse().ok()?,
            "--stats-every" => options.stats_every = positive(&value)?,
            _ => return None,
        }
    }
    Some(options)
}

/// A --playlists value: the file, and the title it is for when it names one.
fn playlists_of(value: &str) -> (Option<u32>, &str) {
    if let Some((title, path)) = value.split_once('=')
        && let Ok(title) = u32::from_str_radix(title, 16)
    {
        return (Some(title), path);
    }
    (None, value)
}

/// What the relay serves: the files `named` by --playlists and, with
/// `release`, the release's own for every title they leave without one. A
/// file named for no title is for all the others, so it leaves none.
fn playlists(named: &[String], release: bool) -> Result<Playlists, String> {
    if named.len() > MOST_PLAYLISTS {
        return Err(format!("more than {MOST_PLAYLISTS} playlists"));
    }
    let mut playlists = Playlists::default();
    let mut others = false;
    for value in named {
        let (title, path) = playlists_of(value);
        let file = fs::read(path).map_err(|error| format!("cannot read {path}: {error}"))?;
        if file.is_empty() || file.len() > LARGEST_FILE {
            return Err(format!("{path} has {} bytes; it must have 1 to {LARGEST_FILE}", file.len()));
        }
        if !playlists.add(title, file) {
            return Err(format!("{path} is a second playlists file for the same title"));
        }
        others |= title.is_none();
    }
    if release && !others {
        for &(title, file) in RELEASE_PLAYLISTS {
            playlists.add(Some(title), file.to_vec());
        }
    }
    Ok(playlists)
}

/// Takes one connection, says `text` and closes it. Waits on nobody: what the
/// socket will not take at once is dropped, so a client that reads nothing
/// cannot hold up the players.
fn answer_status(listening: &TcpListener, relay: &Relay) {
    while let Ok((mut client, _)) = listening.accept() {
        if client.set_nonblocking(true).is_err() {
            continue;
        }
        let answer = format!(
            "HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n{}",
            relay.status()
        );
        let mut ignored = [0; 512];
        let _ = client.read(&mut ignored);
        let _ = client.write_all(answer.as_bytes());
        let _ = client.shutdown(Shutdown::Both);
    }
}

fn run(options: Options) -> Result<(), String> {
    let hello_password = size_of::<Hello>() - 12;
    if options.password.len() >= hello_password {
        return Err(format!("the password is longer than {} characters", hello_password - 1));
    }
    if options.public && !options.password.is_empty() {
        return Err("--public is a relay without a password, and it was given one".into());
    }
    if let Some(path) = &options.log_file {
        let file = OpenOptions::new()
            .create(true)
            .append(true)
            .open(path)
            .map_err(|error| format!("cannot write {path}: {error}"))?;
        log::to_file(file);
    }
    let playlists = playlists(&options.playlists, options.release_playlists)?;

    let inherited_socket = handoff::adopt_udp_socket();
    let socket_inherited = inherited_socket.is_some();
    let socket = match inherited_socket {
        Some(sock) => sock,
        None => UdpSocket::bind((Ipv4Addr::UNSPECIFIED, options.port))
            .map_err(|error| format!("cannot listen on UDP port {}: {error}", options.port))?,
    };
    socket.set_read_timeout(Some(WAIT)).map_err(|error| error.to_string())?;
    let receiving = socket.try_clone().map_err(|error| error.to_string())?;
    let mut status = None;
    if options.status_port != 0 {
        let listening = TcpListener::bind((options.status_address, options.status_port)).map_err(|error| {
            format!("cannot listen on {}, TCP port {}: {error}", options.status_address, options.status_port)
        })?;
        listening.set_nonblocking(true).map_err(|error| error.to_string())?;
        status = Some(listening);
    }
    if options.perf_port != 0 {
        let listening = TcpListener::bind((options.perf_address, options.perf_port))
            .map_err(|error| format!("cannot listen on {}, TCP port {}: {error}", options.perf_address, options.perf_port));
        let reports = if options.perf_db.is_empty() {
            Err("--perf-port without --perf-db: nowhere to keep them".to_string())
        } else {
            perf::Perf::open(&options.perf_db, Instant::now(), perf::today())
        };
        match (listening, reports) {
            (Ok(listening), Ok(reports)) => {
                // Its own thread: a report is written to a file, and the
                // players' packets do not wait for a disk.
                std::thread::Builder::new()
                    .name("perf".into())
                    .spawn(move || perf::serve(listening, reports))
                    .map_err(|error| error.to_string())?;
            }
            (Err(why), _) | (_, Err(why)) => log!("performance reports: not taken: {why}"),
        }
    }
    let mut counts = None;
    if options.stats_port != 0 {
        let listening = TcpListener::bind((options.stats_address, options.stats_port)).map_err(|error| {
            format!("cannot listen on {}, TCP port {}: {error}", options.stats_address, options.stats_port)
        });
        match (listening, stats::Askers::new(Instant::now())) {
            (Ok(listening), Ok(askers)) => {
                let published = Arc::new(Mutex::new(String::new()));
                let served = Arc::clone(&published);
                std::thread::Builder::new()
                    .name("stats".into())
                    .spawn(move || stats::serve(listening, served, askers))
                    .map_err(|error| error.to_string())?;
                counts = Some((stats::Stats::new(Duration::from_secs(options.stats_every)), published));
            }
            (Err(why), _) | (_, Err(why)) => log!("live counts: not served: {why}"),
        }
    }
    let stop = Arc::new(AtomicBool::new(false));
    for signal in [signal_hook::consts::SIGINT, signal_hook::consts::SIGTERM] {
        signal_hook::flag::register(signal, Arc::clone(&stop)).map_err(|error| error.to_string())?;
    }
    log!(
        "mw2-relay, protocol {PROTOCOL}, on UDP port {}, {}, at most {} copies, {} from one address listing {} \
         sessions, {} packets a second from one copy and {} from all, of {} bytes, {} playlists",
        options.port,
        if options.password.is_empty() { "public: anyone joins" } else { "with a password" },
        options.most,
        options.per_address,
        options.sessions_per_address,
        options.rate,
        options.total_rate,
        options.payload,
        playlists.count()
    );

    let limits = Limits {
        password: options.password,
        most: options.most,
        per_address: options.per_address,
        sessions_per_address: options.sessions_per_address,
        payload: options.payload,
        copy: Rate::of(options.rate),
        all: Rate::of(options.total_rate),
    };
    let mut relay = Relay::new(socket, limits, playlists);
    if let Some(path) = &options.handoff_file {
        let now_ms = handoff::now_unix_ms();
        if let Some(snapshot) = handoff::load_and_remove(std::path::Path::new(path), now_ms) {
            let age_ms = now_ms.saturating_sub(snapshot.saved_at_ms);
            let (restored_copies, restored_listings) =
                relay.import_handoff(snapshot.keys, &snapshot.copies, &snapshot.listings, Instant::now());
            if let (Some((stats, _)), Some(saved_stats)) = (&mut counts, &snapshot.stats) {
                stats.import_peaks(saved_stats);
            }
            log!(
                "handoff: restored {restored_copies} copies and {restored_listings} listings \
                 (age {age_ms} ms, socket inherited={socket_inherited})"
            );
        }
    }
    handoff::notify_ready();
    let mut packet = vec![0; LARGEST];
    let mut swept = Instant::now();
    let mut looked = Instant::now();
    let mut sampled: Option<Instant> = None;
    while !stop.load(Ordering::Relaxed) {
        match receiving.recv_from(&mut packet) {
            Ok((size, SocketAddr::V4(from))) => relay.heard(&packet[..size], from),
            Ok(_) => {}
            // The wait ran out, or a signal ended it; the loop's own checks follow.
            Err(_) => {}
        }
        let now = Instant::now();
        if let Some(listening) = &status
            && now.duration_since(looked) >= WAIT
        {
            looked = now;
            answer_status(listening, &relay);
        }
        if now.duration_since(swept) >= Duration::from_secs(1) {
            relay.sweep();
            swept = now;
        }
        if let Some((stats, published)) = &mut counts
            && sampled.is_none_or(|sampled| now.duration_since(sampled) >= Duration::from_secs(options.stats_every))
        {
            sampled = Some(now);
            relay.sample(stats, time::OffsetDateTime::now_utc().unix_timestamp());
            if let Ok(mut held) = published.lock() {
                *held = stats.json();
            }
        }
    }
    if let Some(path) = &options.handoff_file {
        let now = Instant::now();
        let (keys, copies, listings) = relay.export_handoff(now);
        let copy_count = copies.len();
        let listing_count = listings.len();
        let snapshot = handoff::Snapshot {
            saved_at_ms: handoff::now_unix_ms(),
            keys,
            copies,
            listings,
            stats: counts.as_ref().map(|(stats, _)| stats.export_peaks()),
        };
        match handoff::save_file(std::path::Path::new(path), &snapshot) {
            Ok(()) => match handoff::store_udp_socket(&receiving) {
                Ok(stored) => log!(
                    "handoff: saved {copy_count} copies and {listing_count} listings (socket stored={stored})"
                ),
                Err(why) => log!(
                    "handoff: saved {copy_count} copies and {listing_count} listings (socket store failed: {why})"
                ),
            },
            Err(why) => log!("handoff: save failed: {why}"),
        }
    }
    log!("stopped");
    Ok(())
}

fn main() -> ExitCode {
    let Some(options) = options() else {
        eprintln!("{USAGE}");
        return ExitCode::from(2);
    };
    match run(options) {
        Ok(()) => ExitCode::SUCCESS,
        Err(why) => {
            eprintln!("mw2-relay: {why}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;

    /// Every playlists file of the repository, each as --playlists names it:
    /// the nine titles' and, under an id no title has, Black Ops II's Zombies.
    fn every_file() -> Vec<(u32, String)> {
        let here = Path::new(env!("CARGO_MANIFEST_DIR"));
        let mut files: Vec<(u32, String)> = fs::read_dir(here)
            .unwrap()
            .map(|entry| entry.unwrap().file_name().into_string().unwrap())
            .filter(|name| name.starts_with("playlists") && name.ends_with(".info"))
            .map(|name| {
                let title = match name.as_str() {
                    "playlists.info" => 0x41560817,
                    "playlists_mw3.info" => 0x415608CB,
                    "playlists_cod4.info" => 0x415607E6,
                    "playlists_aw.info" => 0x41560914,
                    "playlists_bo3.info" => 0x4156091D,
                    "playlists_waw.info" => 0x4156081C,
                    "playlists_bo1.info" => 0x41560855,
                    "playlists_ghosts.info" => 0x415608FC,
                    "playlists_bo2.info" => 0x415608C3,
                    "playlists_bo2_zm.info" => 0xB02_0000,
                    other => panic!("{other} is a playlists file of no title known here"),
                };
                (title, here.join(name).to_str().unwrap().to_string())
            })
            .collect();
        files.sort();
        files
    }

    #[test]
    fn holds_every_playlists_file_at_once() {
        let files = every_file();
        assert_eq!(files.len(), 10, "the nine titles' files and Black Ops II's Zombies");
        let named: Vec<String> = files.iter().map(|(title, path)| format!("{title:x}={path}")).collect();
        let held = playlists(&named, false).unwrap();
        assert_eq!(held.count(), files.len());
        for (title, path) in &files {
            assert!(held.of(*title) == fs::read(path).unwrap(), "{path} is held whole");
        }
        assert!(held.of(0x12345678).is_empty(), "and a title with none has none");
    }

    #[test]
    fn takes_a_file_for_each_title_and_one_more() {
        assert!(MOST_PLAYLISTS > RELEASE_PLAYLISTS.len(), "room for every title and the others' file");
        let file = &every_file()[0].1;
        let named = |count: usize| (0..count).map(|title| format!("{:x}={file}", 0x100 + title)).collect::<Vec<_>>();
        assert_eq!(playlists(&named(MOST_PLAYLISTS), false).unwrap().count(), MOST_PLAYLISTS);
        assert_eq!(playlists(&named(MOST_PLAYLISTS + 1), false).err().unwrap(), "more than 16 playlists");
    }

    #[test]
    fn the_release_s_playlists_fill_in_for_the_titles_not_named() {
        let held = playlists(&[], true).unwrap();
        assert_eq!(held.count(), RELEASE_PLAYLISTS.len());
        for &(title, file) in RELEASE_PLAYLISTS {
            assert!(!file.is_empty() && file.len() <= LARGEST_FILE);
            assert!(held.of(title) == file);
        }
        assert!(playlists(&[], false).unwrap().of(0x41560817).is_empty(), "--no-playlists: none");

        // A title's own file comes before the release's, and a file for the
        // others before all of the release's.
        let (zombies, other) = (&every_file()[0].1, 0x415608CBu32);
        let named = playlists(&[format!("41560817={zombies}")], true).unwrap();
        assert!(named.of(0x41560817) == fs::read(zombies).unwrap());
        assert!(named.of(other) == RELEASE_PLAYLISTS.iter().find(|(title, _)| *title == other).unwrap().1);
        let for_all = playlists(&[zombies.clone()], true).unwrap();
        assert_eq!(for_all.count(), 1);
        assert!(for_all.of(other) == fs::read(zombies).unwrap());
    }
}
