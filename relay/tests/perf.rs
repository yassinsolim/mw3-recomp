//! The performance reports as the app and the server in front see them: the
//! real program on a real socket (src/perf.rs, docs/perf-reports.md). What a
//! report may hold and how groups are made is tested beside the code; here,
//! that nothing of where a report came from is left behind.

use std::io::{Read, Write};
use std::net::TcpStream;
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicU16, Ordering};
use std::thread;
use std::time::{Duration, Instant};

const FROM: &str = "203.0.113.50";

static STARTED: AtomicU16 = AtomicU16::new(0);

struct Relay {
    child: Child,
    perf: u16,
    stats: u16,
    file: std::path::PathBuf,
}

impl Relay {
    fn start() -> Relay {
        // Above conformance.rs's ports, which share the machine.
        let place = STARTED.fetch_add(1, Ordering::Relaxed);
        let port = 33000 + (std::process::id() % 200) as u16 * 6 + place * 3;
        let file = std::env::temp_dir().join(format!("mw2-relay-perf-{}-{place}.sqlite", std::process::id()));
        let _ = std::fs::remove_file(&file);
        let child = Command::new(env!("CARGO_BIN_EXE_mw2-relay"))
            .args(["--public", "--port", &port.to_string(), "--perf-port", &(port + 1).to_string()])
            .args(["--perf-db", file.to_str().unwrap(), "--stats-port", &(port + 2).to_string()])
            .env_remove("MW2_RELAY_PASSWORD")
            .stdout(Stdio::piped())
            .spawn()
            .unwrap();
        let relay = Relay { child, perf: port + 1, stats: port + 2, file };
        let started = Instant::now();
        for port in [relay.perf, relay.stats] {
            while TcpStream::connect(("127.0.0.1", port)).is_err() {
                assert!(started.elapsed() < Duration::from_secs(10), "the relay does not answer on port {port}");
                thread::sleep(Duration::from_millis(50));
            }
        }
        relay
    }

    /// The status and the body of the answer to one request.
    fn ask(&self, method: &str, path: &str, body: &str) -> (u16, String) {
        let mut stream = TcpStream::connect(("127.0.0.1", self.perf)).unwrap();
        stream.set_read_timeout(Some(Duration::from_secs(10))).unwrap();
        let request = format!(
            "{method} {path} HTTP/1.1\r\nHost: mw3.yassin.app\r\nX-Forwarded-For: {FROM}\r\nContent-Type: application/json\r\n\
             Content-Length: {}\r\n\r\n{body}",
            body.len()
        );
        // A request the relay refuses by its length is answered before it is
        // all sent, and the rest has nowhere to go.
        let _ = stream.write_all(request.as_bytes());
        let mut answer = String::new();
        let _ = stream.read_to_string(&mut answer);
        let status = answer.split(' ').nth(1).and_then(|status| status.parse().ok()).unwrap_or(0);
        (status, answer.split_once("\r\n\r\n").map(|(_, body)| body.to_string()).unwrap_or_default())
    }

    /// A request that says it has a body and sends none of it.
    fn stall(port: u16, method: &str, path: &str) -> TcpStream {
        let mut stream = TcpStream::connect(("127.0.0.1", port)).unwrap();
        let head = format!("{method} {path} HTTP/1.1\r\nX-Forwarded-For: 203.0.113.66\r\nContent-Length: 2048\r\n\r\n");
        stream.write_all(head.as_bytes()).unwrap();
        stream
    }
}

/// A test that fails leaves no relay running.
impl Drop for Relay {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

fn report(install: u32) -> String {
    format!(
        r#"{{"v":1,"install":"{install:032x}","model":"Retroid Pocket Flip 2","chip":"QTI SM8250, board kona","gpu":"Adreno (TM) 650","driver":"Turnip","driver_version":"Mesa 25.3.0","android":"13","app":"0.1.7 (local)","game":"mw2","game_version":"disc","mode":"campaign","map":"trainer","minutes":7,"fps":58.4,"low1":41.0,"limit":"cpu","preset":"automatic","scene_scale":70,"shadows":"auto","fps_limit":60,"multiplier":1,"thermal":1}}"#
    )
}

#[test]
fn reports_are_taken_capped_and_limited_and_no_address_is_left() {
    let mut relay = Relay::start();
    assert_eq!(relay.ask("GET", "/perf/health", ""), (200, r#"{"ok":true}"#.to_string()));
    assert_eq!(relay.ask("GET", "/", "").0, 404);

    // The size cap: refused by its declared length, before any of it is read.
    let large = format!(r#"{{"v":1,"model":"{}"}}"#, "x".repeat(4000));
    assert_eq!(relay.ask("POST", "/perf", &large).0, 413);
    assert_eq!(relay.ask("POST", "/perf", r#"{"v":1}"#).0, 400);

    // The rate limit: the one that was not a report was of the address's
    // four at once; the one too large was refused before it counted.
    assert_eq!(relay.ask("POST", "/perf", &report(1)).0, 200);
    assert_eq!(relay.ask("POST", "/perf", &report(2)).0, 200);
    assert_eq!(relay.ask("POST", "/perf", &report(3)).0, 200);
    assert_eq!(relay.ask("POST", "/perf", &report(4)).0, 429);

    let (status, summary) = relay.ask("GET", "/perf/summary", "");
    assert_eq!(status, 200);
    assert!(summary.contains(r#""groups":[]"#), "three reports are no group: {summary}");
    let (status, page) = relay.ask("GET", "/perf", "");
    assert_eq!(status, 200);
    assert!(page.contains("No group has enough reports yet"), "{page}");

    relay.child.kill().unwrap();
    let mut said = String::new();
    relay.child.stdout.take().unwrap().read_to_string(&mut said).unwrap();
    relay.child.wait().unwrap();
    assert!(said.contains("performance reports: taken"), "{said}");
    assert!(!said.contains(FROM), "the log names the address: {said}");

    let mut kept = Vec::new();
    for name in ["", "-wal", "-journal"] {
        let mut path = relay.file.clone().into_os_string();
        path.push(name);
        kept.extend(std::fs::read(&path).unwrap_or_default());
        let _ = std::fs::remove_file(&path);
    }
    assert!(kept.windows(7).any(|window| window == b"trainer"), "the reports are in the file");
    assert!(!kept.windows(FROM.len()).any(|window| window == FROM.as_bytes()), "the file holds the address");
}

#[test]
fn a_body_that_never_comes_holds_nobody_up() {
    let mut relay = Relay::start();
    // What needs no body waits for none.
    let held: Vec<TcpStream> = (0..4)
        .flat_map(|_| [Relay::stall(relay.stats, "GET", "/stats"), Relay::stall(relay.perf, "GET", "/perf/health")])
        .collect();
    for (port, path) in [(relay.stats, "/stats"), (relay.perf, "/perf/health")] {
        let asked = Instant::now();
        let mut stream = TcpStream::connect(("127.0.0.1", port)).unwrap();
        stream.set_read_timeout(Some(Duration::from_secs(20))).unwrap();
        stream.write_all(format!("GET {path} HTTP/1.1\r\nX-Forwarded-For: {FROM}\r\n\r\n").as_bytes()).unwrap();
        let mut answer = String::new();
        stream.read_to_string(&mut answer).unwrap();
        assert!(answer.starts_with("HTTP/1.1 "), "{answer}");
        assert!(asked.elapsed() < Duration::from_secs(2), "{path} waited {:?}", asked.elapsed());
    }
    drop(held);

    // A report sent a byte at a time has one wait for all of it.
    let mut slow = Relay::stall(relay.perf, "POST", "/perf");
    let drip = thread::spawn(move || {
        for _ in 0..16 {
            if slow.write_all(b" ").is_err() {
                break;
            }
            thread::sleep(Duration::from_millis(500));
        }
    });
    thread::sleep(Duration::from_millis(100));
    let asked = Instant::now();
    assert_eq!(relay.ask("GET", "/perf/health", "").0, 200);
    assert!(asked.elapsed() < Duration::from_secs(5), "waited {:?}", asked.elapsed());
    drip.join().unwrap();

    relay.child.kill().unwrap();
    relay.child.wait().unwrap();
    let _ = std::fs::remove_file(&relay.file);
}
