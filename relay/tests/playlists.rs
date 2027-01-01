//! Every playlists file of the release (relay/playlists*.info), read line by
//! line as its title reads it. A title says nothing about a line it cannot
//! use: it drops the line, or the playlist, or runs another game type, and a
//! player finds a menu with less in it or a match of the wrong kind. No phone
//! is at hand when a file changes, so what each title's reader and disc were
//! read for (docs/relay.md, "Playlists") is held here:
//!
//!   * every line is a word the title's reader has, in the block it is in, or
//!     a map of a rotation;
//!   * a game type's script and a rotation's maps are on the title's disc;
//!   * a playlist's number is one the title's table holds, used once, and it
//!     has a name, the largest party it takes and a rotation of at least one
//!     map: no more than the table's rows, none twice, each of a game type
//!     defined above it;
//!   * every category named is defined, and every playlist and category is in
//!     one a menu lists;
//!   * a block's rules fit the title's buffer for them, and names their fields;
//!   * the file fits the room the title has for it, less what the runtime
//!     wraps it in on the way (runtime/online/demonware.cpp, which
//!     tests/demonware_test.cpp checks with these same files), and the relay's.
//!
//! The limits and the disc's names are each title's first release's, read
//! out of its executable and its disc; nothing of either is in this file but
//! the names.

use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::Path;

/// The longest file a relay gives (src/protocol.rs, LARGEST_FILE).
const LARGEST_FILE: usize = 128 * 1024;

/// How a title's menus come by their playlists.
#[derive(Clone, Copy, PartialEq)]
enum Menus {
    /// Find Match lists every playlist.
    All,
    /// A playlist names the categories it is in (`categories`), defined
    /// above it; a category may name its own (`supercategories`).
    Named,
    /// The category TOP includes playlists by number and categories by
    /// letter (`include`), and a category its playlists.
    Included,
    /// The same, where TOP includes categories only: Ghosts opens an empty
    /// list for a playlist straight under it.
    Nested,
    /// A playlist names its one category (`category`), which says which
    /// executable and which menu list it.
    Single,
}

struct Title {
    file: &'static str,
    /// The bytes the title takes, less the runtime's wrapping.
    room: usize,
    /// The playlist numbers its table holds and its menu lists.
    numbers: std::ops::RangeInclusive<u32>,
    /// Whether the numbers must follow each other from the first.
    gapless: bool,
    /// Game types it has room for: both executables' together where two read the file.
    gametypes: usize,
    /// Maps in one playlist's rotation.
    rotation: usize,
    /// Bytes of rules in one game type or playlist, each rule ended by one more.
    rules: usize,
    /// The longest map name.
    map_name: usize,
    /// The largest party a playlist may take, and a co-op one.
    party: u32,
    coop_party: u32,
    /// The fields of a rotation's line: map, game type, weight, and a place
    /// before the weight in Black Ops II's Zombies.
    fields: usize,
    /// The reader's words in a game type, a playlist and a category, but for
    /// those of the playlists here never use (`ranked` asks Xbox LIVE for
    /// arbitration, which nothing answers).
    gametype_words: &'static [&'static str],
    playlist_words: &'static [&'static str],
    category_words: &'static [&'static str],
    menus: Menus,
    /// The script game types on the disc that the title lets a match start.
    scripts: &'static [&'static str],
    /// The disc's maps: a `playlist` block's, and a `playlistCoop` block's.
    maps: &'static [&'static str],
    coop_maps: &'static [&'static str],
    /// The maps of the disc without what a script game type looks for.
    lacking: &'static [(&'static str, &'static [&'static str])],
}

struct Line {
    at: usize,
    raw: String,
    words: Vec<String>,
}

struct Block {
    kind: String,
    name: String,
    at: usize,
    lines: Vec<Line>,
}

/// A line's words as the titles cut them: runs of characters above a space,
/// and a quoted text as one. `//` starts a comment.
fn words(line: &str) -> Vec<String> {
    let mut found = Vec::new();
    let mut rest = line.trim_start();
    while !rest.is_empty() && !rest.starts_with("//") {
        let (word, after) = if let Some(quoted) = rest.strip_prefix('"') {
            match quoted.find('"') {
                Some(end) => (&quoted[..end], &quoted[end + 1..]),
                None => (quoted, ""),
            }
        } else {
            let end = rest.find(|c: char| c <= ' ').unwrap_or(rest.len());
            (&rest[..end], &rest[end..])
        };
        found.push(word.to_string());
        rest = after.trim_start();
    }
    found
}

const OPENERS: [&str; 7] = ["gametype", "playlist", "playlistCoop", "category", "categoryCoop", "supercategory", "maplist"];

/// Everything in `text` a title would drop, misread or not list.
fn problems(title: &Title, text: &str) -> Vec<String> {
    let mut bad = Vec::new();
    if text.len() > title.room || text.len() > LARGEST_FILE {
        bad.push(format!("{} bytes, and the title has room for {}", text.len(), title.room.min(LARGEST_FILE)));
    }
    if !text.is_ascii() || text.contains(['\0', '\r', '\t']) {
        bad.push("a byte that is not plain text".to_string());
    }
    if !text.ends_with('\n') {
        bad.push("the last line is not ended, and the title drops it".to_string());
    }

    // The blocks: a word that opens one ends the one before. Black Ops III's
    // `category` inside a playlist names the playlist's.
    let mut version = None;
    let mut blocks: Vec<Block> = Vec::new();
    for (number, raw) in text.lines().enumerate() {
        let at = number + 1;
        let words = words(raw);
        let Some(first) = words.first() else { continue };
        let names = title.menus == Menus::Single && first == "category" && blocks.last().is_some_and(|b| b.kind == "playlist");
        if first == "version" {
            if version.is_some() || !blocks.is_empty() || words.len() != 2 || !words[1].parse::<u32>().is_ok_and(|v| v > 0) {
                bad.push(format!("line {at}: one version, a number above 0, comes first"));
            }
            version = Some(at);
        } else if OPENERS.contains(&first.as_str()) && !names {
            if words.len() != 2 {
                bad.push(format!("line {at}: {first} takes one name"));
            }
            blocks.push(Block { kind: first.clone(), name: words.get(1).cloned().unwrap_or_default(), at, lines: Vec::new() });
        } else if let Some(block) = blocks.last_mut() {
            block.lines.push(Line { at, raw: raw.to_string(), words });
        } else {
            bad.push(format!("line {at}: {first} is in no block"));
        }
    }
    if version.is_none() {
        bad.push("no version".to_string());
    }

    let text_fits = |line: &Line, most: usize| line.words.len() == 3 && !line.words[2].is_empty() && line.words[2].len() <= most;
    let mut gametypes: BTreeMap<String, usize> = BTreeMap::new();
    let mut scripts: BTreeMap<String, &str> = BTreeMap::new();
    let mut maplists: BTreeMap<&str, Vec<&str>> = BTreeMap::new();
    let mut categories: BTreeMap<&str, &Block> = BTreeMap::new();
    let mut numbers: BTreeMap<&str, BTreeSet<u32>> = BTreeMap::new();
    let mut listed: BTreeSet<String> = BTreeSet::new();
    for (index, block) in blocks.iter().enumerate() {
        let Block { kind, name, at, lines } = block;
        let has = |word: &str| lines.iter().filter(|line| line.words[0] == word).count();
        // What the block's rules take of the title's buffer for them.
        let rules: usize = lines.iter().filter(|line| matches!(line.words[0].as_str(), "rule" | "set")).map(|line| line.words[1..].join(" ").len() + 1).sum();
        if rules >= title.rules {
            bad.push(format!("line {at}: {rules} bytes of rules, and the title holds {}", title.rules - 1));
        }
        match kind.as_str() {
            "gametype" => {
                if name.is_empty() || name.len() > 15 || gametypes.insert(name.to_lowercase(), *at).is_some() {
                    bad.push(format!("line {at}: game type {name} is defined twice, or its name is longer than 15"));
                }
                if gametypes.len() > title.gametypes {
                    bad.push(format!("line {at}: more than {} game types", title.gametypes));
                }
                if has("script") != 1 || has("name") != 1 {
                    bad.push(format!("line {at}: game type {name} needs one script and one name"));
                }
                for line in lines {
                    match line.words[0].as_str() {
                        "script" if line.words.len() != 2 || !title.scripts.contains(&line.words[1].as_str()) => {
                            bad.push(format!("line {}: the disc has no script game type {}", line.at, line.words[1..].join(" ")));
                        }
                        "script" => {
                            scripts.insert(name.to_lowercase(), line.words[1].as_str());
                        }
                        "name" | "abbrv" if !text_fits(line, 63) => bad.push(format!("line {}: a language and a text of at most 63", line.at)),
                        word if !title.gametype_words.contains(&word) => bad.push(format!("line {}: {word} is not a game type's", line.at)),
                        _ => {}
                    }
                }
            }
            "maplist" => {
                let maps: Vec<&str> = lines.iter().map(|line| line.raw.as_str()).collect();
                for line in lines {
                    if !title.maps.contains(&line.raw.as_str()) {
                        bad.push(format!("line {}: the disc has no map {}", line.at, line.raw));
                    }
                }
                if title.menus != Menus::Single || maps.is_empty() || maplists.insert(name, maps).is_some() {
                    bad.push(format!("line {at}: a map list is Black Ops III's, has a map and is defined once"));
                }
            }
            "category" | "categoryCoop" | "supercategory" => {
                // World at War reads a category that follows a playlist's maps as one more of them.
                let after_maps = index > 0 && blocks[index - 1].kind.starts_with("playlist");
                if title.menus == Menus::All || (title.menus == Menus::Named && after_maps) || categories.insert(name, block).is_some() {
                    bad.push(format!("line {at}: category {name} is defined twice, straight after a playlist, or for a title that has none"));
                }
                for line in lines {
                    match line.words[0].as_str() {
                        "name" if !text_fits(line, 63) => bad.push(format!("line {}: a language and a text of at most 63", line.at)),
                        "description" if !text_fits(line, 255) => bad.push(format!("line {}: a language and a text of at most 255", line.at)),
                        "supercategories" => {
                            for upper in &line.words[1..] {
                                if !categories.get(upper.as_str()).is_some_and(|c| c.kind == "supercategory") {
                                    bad.push(format!("line {}: no supercategory {upper} is defined above", line.at));
                                }
                                listed.insert(upper.clone());
                            }
                        }
                        word if !title.category_words.contains(&word) => bad.push(format!("line {}: {word} is not a category's", line.at)),
                        _ => {}
                    }
                }
                if title.menus == Menus::Single && (has("sessionmode") != 1 || has("filter") != 1) {
                    bad.push(format!("line {at}: category {name} names one executable and one menu"));
                }
            }
            _ => {
                let coop = kind == "playlistCoop";
                let (maps, party, categories_of) = if coop { (title.coop_maps, title.coop_party, "categoryCoop") } else { (title.maps, title.party, "category") };
                match name.parse::<u32>() {
                    Ok(number) if title.numbers.contains(&number) && numbers.entry(kind).or_default().insert(number) => {}
                    _ => bad.push(format!("line {at}: playlist {name} is not a number of {:?} used once", title.numbers)),
                }
                if has("name") != 1 || has("maxparty") != 1 {
                    bad.push(format!("line {at}: playlist {name} needs one name and one maxparty: without it a party of two is refused"));
                }
                let mut rotation = BTreeSet::new();
                let mut in_category = matches!(title.menus, Menus::All | Menus::Included | Menus::Nested);
                for (place, line) in lines.iter().enumerate() {
                    match line.words[0].as_str() {
                        "name" if !text_fits(line, 63) => bad.push(format!("line {}: a language and a text of at most 63", line.at)),
                        "description" if !text_fits(line, 255) => bad.push(format!("line {}: a language and a text of at most 255", line.at)),
                        "minparty" | "maxparty" if line.words.len() != 2 || !line.words[1].parse::<u32>().is_ok_and(|n| (1..=party).contains(&n)) => {
                            bad.push(format!("line {}: a party is of 1 to {party}", line.at));
                        }
                        "categories" | "category" => {
                            let known = line.words[1..].iter().all(|named| categories.get(named.as_str()).is_some_and(|c| c.kind == categories_of));
                            let word = if title.menus == Menus::Single { "category" } else { "categories" };
                            if line.words[0] != word || line.words.len() < 2 || !known || in_category || (title.menus == Menus::Single && line.words.len() != 2) {
                                bad.push(format!("line {}: a playlist names, once, categories defined above it", line.at));
                            }
                            in_category = true;
                            listed.extend(line.words[1..].iter().cloned());
                        }
                        word if title.playlist_words.contains(&word) => {}
                        _ => {
                            // Anything else is a map of the rotation: read from the line's first column, cut at commas alone.
                            let fields: Vec<&str> = line.raw.split(',').collect();
                            if fields.len() != title.fields || line.raw.contains(' ') || !fields[title.fields - 1].parse::<u32>().is_ok_and(|weight| weight > 0) {
                                bad.push(format!("line {}: {:?} is neither a playlist's word nor map,game type,weight", line.at, line.raw));
                                continue;
                            }
                            if !gametypes.get(&fields[1].to_lowercase()).is_some_and(|defined| defined < at) {
                                bad.push(format!("line {}: game type {} is not defined above the playlist", line.at, fields[1]));
                            }
                            // Advanced Warfare counts a map under an empty line or a comment as a mistake.
                            let above = if place == 0 { *at } else { lines[place - 1].at };
                            if matches!(title.menus, Menus::Included | Menus::Nested) && line.at != above + 1 {
                                bad.push(format!("line {}: a map's line follows a line of its playlist", line.at));
                            }
                            let script = scripts.get(&fields[1].to_lowercase()).copied().unwrap_or_default();
                            for map in maplists.get(fields[0]).cloned().unwrap_or(vec![fields[0]]) {
                                if !maps.contains(&map) || map.len() > title.map_name {
                                    bad.push(format!("line {}: the disc has no map {map} for this menu", line.at));
                                }
                                if title.lacking.iter().any(|(lacks, on)| *lacks == script && on.contains(&map)) {
                                    bad.push(format!("line {}: {map} has not what {script} looks for", line.at));
                                }
                                if !rotation.insert((map, fields[1..title.fields - 1].join(","))) {
                                    bad.push(format!("line {}: {map} is in the rotation twice with this game type", line.at));
                                }
                            }
                        }
                    }
                }
                if rotation.is_empty() || rotation.len() > title.rotation {
                    bad.push(format!("line {at}: playlist {name} has a rotation of {}, and the title takes 1 to {}", rotation.len(), title.rotation));
                }
                if !in_category {
                    bad.push(format!("line {at}: playlist {name} is in no category, and no menu lists it"));
                }
            }
        }
    }

    for (kind, used) in &numbers {
        let first = *title.numbers.start();
        if title.gapless && used.iter().copied().ne(first..first + used.len() as u32) {
            bad.push(format!("the numbers of {kind} do not follow each other from {first}"));
        }
    }
    if numbers.get("playlist").is_none_or(|used| used.is_empty()) {
        bad.push("no playlist".to_string());
    }

    // What TOP includes, and what that includes: each playlist and category
    // once, a category by a letter A to S and in TOP alone, twenty to a list.
    if matches!(title.menus, Menus::Included | Menus::Nested) {
        let mut open = vec!["TOP".to_string()];
        while let Some(name) = open.pop() {
            let Some(category) = categories.get(name.as_str()) else {
                bad.push(format!("category {name} is included and not defined"));
                continue;
            };
            if !listed.insert(name.clone()) {
                bad.push(format!("category {name} is included twice"));
                continue;
            }
            let items: Vec<(usize, &str)> = category
                .lines
                .iter()
                .filter(|line| line.words[0] == "include")
                .flat_map(|line| line.words.get(1).map_or("", |items| items.as_str()).split(',').map(|item| (line.at, item)))
                .collect();
            if items.len() > 20 {
                bad.push(format!("line {}: category {name} includes more than 20", category.at));
            }
            for (at, item) in items {
                match item.parse::<u32>() {
                    Ok(_) if name == "TOP" && title.menus == Menus::Nested => bad.push(format!("line {at}: TOP includes categories only")),
                    Ok(number) if numbers.get("playlist").is_some_and(|used| used.contains(&number)) && listed.insert(format!("playlist {number}")) => {}
                    Ok(number) => bad.push(format!("line {at}: playlist {number} is included twice, or not defined")),
                    Err(_) if name == "TOP" && item.len() == 1 && ("A"..="S").contains(&item) => open.push(item.to_string()),
                    Err(_) => bad.push(format!("line {at}: {item} is not a category A to S that TOP includes")),
                }
            }
        }
        for number in numbers.get("playlist").into_iter().flatten() {
            if !listed.contains(&format!("playlist {number}")) {
                bad.push(format!("playlist {number} is in no category TOP includes, and no menu lists it"));
            }
        }
    }
    // Ghosts' multiplayer lists the categories of class CORE and Extinction
    // those of ALIENS; both list one of no class, and then meet in its lobbies.
    if title.menus == Menus::Nested {
        for (name, category) in categories.iter().filter(|(name, _)| **name != "TOP") {
            let classes: Vec<&str> =
                category.lines.iter().filter(|line| line.words[0] == "categoryclass").map(|line| line.words[1..].first().map_or("", String::as_str)).collect();
            let &[class @ ("CORE" | "ALIENS")] = classes.as_slice() else {
                bad.push(format!("line {}: category {name} needs one categoryclass, CORE or ALIENS", category.at));
                continue;
            };
            let included: BTreeSet<&str> =
                category.lines.iter().filter(|line| line.words[0] == "include").flat_map(|line| line.words[1..].iter()).flat_map(|items| items.split(',')).collect();
            for playlist in blocks.iter().filter(|block| block.kind == "playlist" && included.contains(block.name.as_str())) {
                for gametype in playlist.lines.iter().filter_map(|line| line.raw.split(',').nth(1).filter(|_| !line.raw.contains(' '))) {
                    let script = scripts.get(&gametype.to_lowercase()).copied().unwrap_or_default();
                    if (script == "aliens") != (class == "ALIENS") {
                        bad.push(format!("line {}: a category of class {class} has game type {gametype} in playlist {}", category.at, playlist.name));
                    }
                }
            }
        }
    }
    for (name, category) in &categories {
        if !listed.contains(*name) {
            bad.push(format!("line {}: category {name} holds nothing, or nothing holds it", category.at));
        }
    }
    bad
}

const GAMETYPE_WORDS: &[&str] = &["name", "script", "teambased", "rule"];

const MW2: Title = Title {
    file: "playlists.info",
    room: 0x20000 - 1,
    numbers: 0..=23,
    gapless: true,
    gametypes: 32,
    rotation: 210,
    rules: 2048,
    map_name: 15,
    party: 18,
    coop_party: 0,
    fields: 3,
    gametype_words: &["name", "script", "teambased", "hardcore", "rule"],
    playlist_words: &["name", "description", "rule", "minparty", "maxparty"],
    category_words: &[],
    menus: Menus::All,
    scripts: &["war", "dm", "dom", "sd", "dd", "koth", "ctf", "sab"],
    maps: &[
        "mp_afghan", "mp_derail", "mp_estate", "mp_favela", "mp_highrise", "mp_invasion", "mp_checkpoint", "mp_quarry",
        "mp_rundown", "mp_rust", "mp_boneyard", "mp_nightshift", "mp_subbase", "mp_terminal", "mp_underpass", "mp_brecourt",
    ],
    coop_maps: &[],
    lacking: &[],
};

/// Call of Duty 4 has no `minparty`, and room for half of Modern Warfare 2's file.
const COD4: Title = Title {
    file: "playlists_cod4.info",
    room: 0xFFFF,
    numbers: 0..=31,
    gapless: true,
    gametypes: 32,
    rotation: 128,
    rules: 1024,
    map_name: 31,
    party: 24,
    coop_party: 0,
    fields: 3,
    gametype_words: GAMETYPE_WORDS,
    playlist_words: &["name", "description", "rule", "maxparty"],
    category_words: &[],
    menus: Menus::All,
    scripts: &["war", "dm", "dom", "sd", "koth", "sab"],
    maps: &[
        "mp_backlot", "mp_bloc", "mp_bog", "mp_cargoship", "mp_citystreets", "mp_convoy", "mp_countdown", "mp_crash",
        "mp_crossfire", "mp_farm", "mp_overgrown", "mp_pipeline", "mp_shipment", "mp_showdown", "mp_strike", "mp_vacant",
    ],
    coop_maps: &[],
    lacking: &[],
};

/// Modern Warfare 3's menu never lists playlist 0, and lists twenty where no
/// category sorts them. Its rules share 0x19000 bytes with the map names,
/// more than the file may be. A game type has a short name too (`abbrv`).
const MW3: Title = Title {
    file: "playlists_mw3.info",
    room: 0xF000 - (8 + 4 * 256) - 11,
    numbers: 1..=20,
    gapless: false,
    gametypes: 64,
    rotation: 2048,
    rules: 0x19000,
    map_name: 15,
    party: 18,
    coop_party: 0,
    fields: 3,
    gametype_words: &["name", "abbrv", "script", "teambased", "hardcore", "rule"],
    playlist_words: &["name", "description", "rule", "minparty", "maxparty"],
    category_words: &[],
    menus: Menus::All,
    scripts: &[
        "war", "dm", "dom", "conf", "sd", "dd", "koth", "ctf", "sab", "tdef", "grnd", "infect", "gun", "oic", "jugg",
        "tjugg",
    ],
    maps: &[
        "mp_alpha", "mp_bootleg", "mp_bravo", "mp_carbon", "mp_dome", "mp_exchange", "mp_hardhat", "mp_interchange",
        "mp_lambeth", "mp_mogadishu", "mp_paris", "mp_plaza2", "mp_radar", "mp_seatown", "mp_underground", "mp_village",
    ],
    coop_maps: &[],
    lacking: &[],
};

/// Advanced Warfare's reader is Modern Warfare 3's with categories: 40
/// playlists that can be listed, a party of 12 at most. Its Uplink is the
/// script `ball`, its Momentum `twar` and its Exo Survival `horde`; four of
/// its maps have no spawns for Uplink, and two of them one of Momentum's
/// three kinds.
const AW: Title = Title {
    file: "playlists_aw.info",
    numbers: 1..=40,
    party: 12,
    category_words: &["name", "description", "include", "categoryclass"],
    menus: Menus::Included,
    scripts: &["war", "dm", "dom", "hp", "ball", "twar", "conf", "sd", "sr", "ctf", "infect", "gun", "horde"],
    maps: &[
        "mp_comeback", "mp_detroit", "mp_greenband", "mp_instinct", "mp_lab2", "mp_laser2", "mp_levity", "mp_prison",
        "mp_recovery", "mp_refraction", "mp_solar", "mp_terrace", "mp_venus",
    ],
    lacking: &[("ball", &["mp_comeback", "mp_detroit", "mp_terrace", "mp_venus"]), ("twar", &["mp_comeback", "mp_venus"])],
    ..MW3
};

/// Black Ops III's two executables read the one file and list a category
/// each. A line of a rotation may name a list of maps, a rule is every
/// block's out of 0x4000 bytes, and a game type has no `teambased`. Its
/// Hardpoint is the script `koth`, its Uplink `ball` and its Safeguard
/// `escort`; `gun` goes through wager matches and is not here. Playlist 0
/// may be the menus' word for none.
const BO3: Title = Title {
    file: "playlists_bo3.info",
    room: 0xFFFF - 64 - 11 - 15 - 1,
    numbers: 1..=249,
    gapless: false,
    gametypes: 64,
    rotation: 4096,
    rules: 0x4000,
    map_name: 63,
    party: 12,
    coop_party: 0,
    fields: 3,
    gametype_words: &["name", "script", "rule"],
    playlist_words: &["name", "description", "rule", "minparty", "maxparty"],
    category_words: &["name", "description", "rule", "sessionmode", "filter"],
    menus: Menus::Single,
    scripts: &["tdm", "dm", "dom", "koth", "conf", "sd", "ctf", "dem", "ball", "escort", "zclassic"],
    maps: &[
        "mp_apartments", "mp_biodome", "mp_chinatown", "mp_ethiopia", "mp_havoc", "mp_infection", "mp_metro", "mp_redwood",
        "mp_sector", "mp_spire", "mp_stronghold", "mp_veiled", "zm_zod",
    ],
    coop_maps: &[],
    lacking: &[],
};

/// World at War's two executables read the one file: the multiplayer one the
/// `playlist` and `category` blocks, the campaign's the `playlistCoop` and
/// `categoryCoop` ones, and both every game type. Its Team Deathmatch is the
/// script `tdm`; its `twar` is War.
const WAW: Title = Title {
    file: "playlists_waw.info",
    room: 0xFFFF,
    numbers: 0..=31,
    gapless: true,
    gametypes: 31,
    rotation: 128,
    rules: 1024,
    map_name: 31,
    party: 24,
    coop_party: 4,
    fields: 3,
    gametype_words: GAMETYPE_WORDS,
    playlist_words: &["name", "description", "rule", "maxparty"],
    category_words: &["name", "description"],
    menus: Menus::Named,
    scripts: &["tdm", "dm", "dom", "twar", "sd", "koth", "ctf", "sab", "cmp", "zom"],
    maps: &[
        "mp_airfield", "mp_asylum", "mp_castle", "mp_courtyard", "mp_dome", "mp_downfall", "mp_hangar", "mp_makin",
        "mp_outskirts", "mp_roundhouse", "mp_seelow", "mp_shrine", "mp_suburban",
    ],
    coop_maps: &[
        "mak", "pel1", "pel2", "pel1a", "pel1b", "see1", "see2", "ber1", "ber2", "oki2", "oki3", "ber3", "ber3b",
        "nazi_zombie_prototype",
    ],
    lacking: &[],
};

/// Black Ops' two executables read the one file as World at War's do. Its
/// tables are the whole file's: 0x8000 bytes for every name and every map
/// line, as many for every rule, which a file of no more than that cannot
/// fill. The wager game types (gun, oic, hlnd, shrp) are on the disc and not
/// here: they skip their own setup outside a Wager Match.
const BO1: Title = Title {
    file: "playlists_bo1.info",
    room: 0x8000,
    numbers: 0..=63,
    gapless: true,
    gametypes: 63,
    rotation: 4096,
    rules: 0x8000,
    map_name: 31,
    party: 18,
    coop_party: 4,
    fields: 3,
    gametype_words: GAMETYPE_WORDS,
    playlist_words: &["name", "description", "rule", "minparty", "maxparty"],
    category_words: &["name", "description"],
    menus: Menus::Named,
    scripts: &["tdm", "dm", "dom", "sd", "dem", "koth", "ctf", "sab", "zom"],
    maps: &[
        "mp_array", "mp_cairo", "mp_cosmodrome", "mp_cracked", "mp_crisis", "mp_duga", "mp_firingrange", "mp_hanoi",
        "mp_havoc", "mp_mountain", "mp_nuked", "mp_radiation", "mp_russianbase", "mp_villa",
    ],
    coop_maps: &["zombie_theater", "zombie_pentagon"],
    lacking: &[("dem", &["mp_array", "mp_duga", "mp_hanoi", "mp_mountain", "mp_nuked", "mp_radiation"])],
};

/// Ghosts' reader is Modern Warfare 3's with categories: 40 playlists that
/// can be listed, a party of 12 at most. Its disc has no Gun Game and no
/// Drop Zone; Hunted is `sotf`, and `mugger` and `horde` are not a public
/// match's. Extinction, `aliens`, reads the same file.
const GHOSTS: Title = Title {
    file: "playlists_ghosts.info",
    numbers: 1..=40,
    party: 12,
    playlist_words: &["name", "description", "rule", "minparty", "maxparty"],
    category_words: &["name", "description", "include", "categoryclass"],
    menus: Menus::Nested,
    scripts: &["war", "dm", "dom", "conf", "sd", "sr", "blitz", "cranked", "infect", "sotf", "sotf_ffa", "grind", "aliens"],
    maps: &[
        "mp_chasm", "mp_dart", "mp_fahrenheit", "mp_flooded", "mp_frag", "mp_hashima", "mp_lonestar", "mp_prisonbreak",
        "mp_skeleton", "mp_snow", "mp_sovereign", "mp_strikezone", "mp_warhawk", "mp_zebra", "mp_alien_town",
    ],
    ..MW3
};

/// Black Ops II's one executable reads a file for each mode. Its rules are
/// the whole file's, 0x4000 bytes of them, which a file of no more than that
/// cannot fill. Its Hardpoint is the script `koth`, and its Sticks and Stones
/// `sas`; the scripts on the disc that no map of it has the pieces for (res,
/// sab, bwars, hack, hun, pur, tag, tdef) are not here.
const BO2: Title = Title {
    file: "playlists_bo2.info",
    room: 0x4000,
    numbers: 0..=199,
    gapless: false,
    gametypes: 63,
    rotation: 0x1000,
    rules: 0x4000,
    map_name: 63,
    party: 18,
    coop_party: 0,
    fields: 3,
    gametype_words: GAMETYPE_WORDS,
    playlist_words: &["name", "description", "rule", "minparty", "maxparty"],
    category_words: &["name", "description", "filter"],
    menus: Menus::Named,
    scripts: &["tdm", "dm", "dom", "koth", "conf", "sd", "dem", "ctf", "hq", "gun", "oic", "sas", "shrp"],
    maps: &[
        "mp_carrier", "mp_dockside", "mp_drone", "mp_express", "mp_hijacked", "mp_la", "mp_meltdown", "mp_nightclub",
        "mp_overflow", "mp_raid", "mp_slums", "mp_socotra", "mp_turbine", "mp_village",
    ],
    coop_maps: &[],
    lacking: &[],
};

/// Its Zombies: a map's line names a place on the map before the weight, and
/// a party is a team of Grief at most.
const BO2_ZOMBIES: Title = Title {
    file: "playlists_bo2_zm.info",
    party: 4,
    fields: 4,
    scripts: &["zclassic", "zstandard", "zgrief"],
    maps: &["zm_transit"],
    ..BO2
};

const TITLES: &[&Title] = &[
    &MW2,
    &COD4,
    &MW3,
    &AW,
    &BO3,
    &WAW,
    &BO1,
    &GHOSTS,
    &BO2,
    &BO2_ZOMBIES,
];

fn file(name: &str) -> String {
    fs::read_to_string(Path::new(env!("CARGO_MANIFEST_DIR")).join(name)).unwrap()
}

#[test]
fn every_title_can_read_its_playlists() {
    for title in TITLES {
        let bad = problems(title, &file(title.file));
        assert!(bad.is_empty(), "{}:\n{}", title.file, bad.join("\n"));
    }
}

/// A playlists file added to the release is read here too.
#[test]
fn no_playlists_file_goes_unread() {
    let known: BTreeSet<&str> = TITLES.iter().map(|title| title.file).collect();
    for entry in fs::read_dir(env!("CARGO_MANIFEST_DIR")).unwrap() {
        let name = entry.unwrap().file_name().into_string().unwrap();
        if name.starts_with("playlists") && name.ends_with(".info") {
            assert!(known.contains(name.as_str()), "{name} is read by no title here");
        }
    }
}

/// The reading finds what it is for: each of these is a line as a title
/// would drop or misread it, put into a file of the release.
#[test]
fn a_line_a_title_would_drop_is_found() {
    let found = |title: &Title, from: &str, to: &str, what: &str| {
        let good = file(title.file);
        let changed = good.replacen(from, to, 1);
        assert_ne!(good, changed, "{} has no {from:?}", title.file);
        let bad = problems(title, &changed);
        assert!(bad.iter().any(|problem| problem.contains(what)), "{from:?} as {to:?} in {}: {bad:?}", title.file);
    };
    found(&MW2, "script dd\n", "script dem\n", "no script game type");
    found(&MW2, "playlist 1\n", "playlist 0\n", "used once");
    found(&MW2, "playlist 6\n", "playlist 7\n", "do not follow");
    found(&MW2, "playlist 6\n", "playlist 24\n", "used once");
    found(&MW2, "mp_afghan,tdm,1\n", "mp_afghan, tdm, 1\n", "neither a playlist's word");
    found(&MW2, "mp_afghan,tdm,1\n", " mp_afghan,tdm,1\n", "neither a playlist's word");
    found(&MW2, "mp_afghan,tdm,1\n", "mp_afghan,tdm,0\n", "neither a playlist's word");
    found(&MW2, "mp_afghan,tdm,1\n", "mp_crash,tdm,1\n", "no map");
    found(&MW2, "mp_afghan,tdm,1\n", "mp_afghan,tdm,1\nmp_afghan,tdm,2\n", "twice");
    found(&MW2, "mp_afghan,tdm,1\n", "mp_afghan,oneflag,1\n", "not defined above");
    found(&MW2, "maxparty 9\n", "maxparty 19\n", "a party is of");
    found(&MW2, "maxparty 9\n", "", "needs one name and one maxparty");
    found(&MW2, "gametype ffa\n", "gametype tdm\n", "defined twice");
    found(&MW2, "\nversion 3\n", "\nversion 3\nversion 4\n", "comes first");
    found(&MW2, "rule set g_hardcore 1\n", &"rule set g_hardcore 1\n".repeat(200), "bytes of rules");
    found(&MW2, "\nversion ", &format!("\n{}version ", "// More than the title has room for.\n".repeat(4000)), "has room for");
    let good = file(MW2.file);
    assert!(problems(&MW2, good.trim_end()).iter().any(|problem| problem.contains("not ended")));
    let (types, lists) = good.split_at(good.find("\nplaylist 0\n").unwrap() + 1);
    assert!(problems(&MW2, types).iter().any(|problem| problem == "no playlist"));
    assert!(problems(&MW2, &format!("version 3\n{lists}")).iter().any(|problem| problem.contains("not defined above")));
    found(&COD4, "maxparty 9\n", "minparty 1\nmaxparty 9\n", "neither a playlist's word");
    found(&AW, "mp_refraction,uplink,1\n", "mp_refraction,uplink,1\nmp_comeback,uplink,1\n", "has not what ball looks for");
    found(&AW, "rule party_minplayers 2\nmp_refraction,dom,1\n", "rule party_minplayers 2\n\nmp_refraction,dom,1\n", "follows a line of its playlist");
    found(&AW, "include 1,2,5,6,7,B,C\n", "include 1,2,5,6,B,C\n", "in no category TOP includes");
    found(&AW, "include 3\n", "include 3,D\n", "is not a category A to S that TOP includes");
    found(&BO3, "mp_disc,sd,1\n", "mp_disk,sd,1\n", "no map");
    found(&BO3, "mp_disc,ctf,1\n", "mp_disc,gun,1\n", "not defined above");
    found(&BO3, "script escort\n", "script gun\n", "no script game type");
    found(&BO3, "category core\nminparty 1\nmaxparty 8\n", "minparty 1\nmaxparty 8\n", "in no category");
    found(&BO3, "category core\nminparty 1\nmaxparty 8\n", "category hardcore\nminparty 1\nmaxparty 8\n", "categories defined above");
    found(&BO3, "playlist 20\n", "playlist 250\n", "used once");
    found(&WAW, "categories player\n", "categories ranked\n", "categories defined above");
    found(&WAW, "categories player\n", "", "in no category");
    found(&WAW, "script tdm\n", "script war\n", "no script game type");
    found(&WAW, "pel1,coop,1\n", "mp_dome,coop,1\n", "no map");
    found(&GHOSTS, "include A,B\n", "include A,B,1\n", "TOP includes categories only");
    found(&GHOSTS, "include A,B\n", "include A,C\n", "included and not defined");
    found(&GHOSTS, "include 1,2,3,4,5,6\n", "include 1,2,3,4,5\n", "in no category TOP includes");
    found(&GHOSTS, "script sr\n", "script grnd\n", "no script game type");
    found(&GHOSTS, "maxparty 8\n", "maxparty 13\n", "a party is of");
    found(&GHOSTS, "categoryclass CORE\n", "", "needs one categoryclass");
    found(&GHOSTS, "include 7\n", "include 6\n", "class ALIENS has game type infect");
    found(&GHOSTS, "categoryclass ALIENS\n", "categoryclass CORE\n", "class CORE has game type aliens");
}
