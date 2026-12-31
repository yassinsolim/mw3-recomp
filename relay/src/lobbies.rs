//! What a player browsing the open lobbies is told of each (protocol.rs,
//! Browse): made from its listing and the title's playlists, and holding
//! nothing that says who or where anyone in it is.

use crate::directory::Listing;
use crate::protocol::*;

/// The attribute a title numbers its playlist by, for those that list one:
/// 0x0006 is the consoles' own search context, and 0 the first word of the
/// titles that list with their publisher's matchmaking
/// (runtime/online/demonware.cpp). Black Ops lists none that is set.
const PLAYLIST: &[(u32, u32)] = &[
    (0x415608CB, 0x0006),
    (0x41560817, 0x0006),
    (0x415607E6, 0x0006),
    (0x41560914, 0),
    (0x4156091D, 0),
    (0x4156081C, 0x0006),
    (0x415608FC, 0),
    (0x415608C3, 0),
];

/// The titles whose co-op or Zombies lobbies number their playlists like the
/// multiplayer's: only the map tells which of the two a lobby is.
const TWO_LISTS: &[u32] = &[
    0x4156081C,
    0x415608C3,
];

/// The map's file name, from the attributes it was packed in; "" when the
/// copy says none, or one that is no file name.
fn map_of(listing: &Listing) -> String {
    let mut name = Vec::new();
    for word in 0..MAP_WORDS as u32 {
        name.extend(listing.value(MAP_NAME + word).unwrap_or(0).to_be_bytes());
    }
    let end = name.iter().position(|&byte| byte == 0).unwrap_or(name.len());
    name.truncate(end);
    if name.iter().any(|byte| !matches!(byte, b'a'..=b'z' | b'0'..=b'9' | b'_')) {
        return String::new();
    }
    String::from_utf8(name).unwrap_or_default()
}

/// The English name of the entry `keyword number` in a playlists file.
fn name_in(file: &str, keyword: &str, number: u32) -> Option<String> {
    let mut lines = file.lines().map(str::trim);
    lines.find(|line| {
        let mut words = line.split_whitespace();
        words.next() == Some(keyword) && words.next().and_then(|word| word.parse().ok()) == Some(number)
    })?;
    lines
        .take_while(|line| !line.starts_with("playlist"))
        .find_map(|line| line.strip_prefix("name english"))
        .map(|name| name.trim().trim_matches('"').to_string())
}

/// What the playlist of a lobby is called; "" when that cannot be said for
/// certain.
fn mode_of(listing: &Listing, map: &str, file: &[u8]) -> String {
    let title = listing.realm.title;
    let Some(&(_, id)) = PLAYLIST.iter().find(|(held, _)| *held == title) else { return String::new() };
    let Some(number) = listing.value(id) else { return String::new() };
    let file = String::from_utf8_lossy(file);
    let name = if map.is_empty() {
        if TWO_LISTS.contains(&title) { None } else { name_in(&file, "playlist", number) }
    } else if map.starts_with("mp_") {
        name_in(&file, "playlist", number)
    } else {
        name_in(&file, "playlistCoop", number)
            .or_else(|| if file.contains(map) { name_in(&file, "playlist", number) } else { None })
    };
    name.unwrap_or_default()
}

/// `text` in a NUL-padded field, cut between two characters if it must be.
fn field<const SIZE: usize>(text: &str) -> [u8; SIZE] {
    let mut end = text.len().min(SIZE - 1);
    while !text.is_char_boundary(end) {
        end -= 1;
    }
    let mut bytes = [0; SIZE];
    bytes[..end].copy_from_slice(&text.as_bytes()[..end]);
    bytes
}

fn small(value: u32) -> u8 {
    value.min(u8::MAX.into()) as u8
}

/// The people in a lobby: what its copy says, or who fills its slots.
pub fn humans(listing: &Listing) -> u32 {
    listing.value(HUMANS).unwrap_or_else(|| listing.filled_public.saturating_add(listing.filled_private))
}

pub fn row(token: u64, listing: &Listing, playlists: &[u8]) -> LobbyRow {
    let map = map_of(listing);
    let filled = listing.filled_public.saturating_add(listing.filled_private);
    let open = listing.open_public.saturating_add(listing.open_private);
    LobbyRow {
        token: Be64::new(token),
        humans: small(humans(listing)),
        slots: small(listing.value(SLOTS).unwrap_or_else(|| filled.saturating_add(open))),
        playing: u8::from(listing.value(PLAYING) == Some(1)),
        bots: small(listing.value(BOTS).unwrap_or(0)),
        mode: field(&mode_of(listing, &map, playlists)),
        map: field(&map),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::directory::Realm;

    fn text(field: &[u8]) -> &str {
        let end = field.iter().position(|&byte| byte == 0).expect("NUL-padded");
        std::str::from_utf8(&field[..end]).unwrap()
    }

    fn map_words(name: &str) -> Vec<(u32, u32)> {
        let mut bytes = [0; MAP_WORDS * 4];
        bytes[..name.len()].copy_from_slice(name.as_bytes());
        (0..MAP_WORDS)
            .map(|at| (MAP_NAME + at as u32, u32::from_be_bytes(bytes[at * 4..at * 4 + 4].try_into().unwrap())))
            .collect()
    }

    fn listing(title: u32, attributes: Vec<(u32, u32)>) -> Listing {
        Listing {
            realm: Realm { title, version: 1 },
            rtt: 5,
            session: [7; SESSION_SIZE],
            open_public: 10,
            open_private: 1,
            filled_public: 6,
            filled_private: 1,
            attributes,
        }
    }

    const MW3: u32 = 0x415608CB;

    #[test]
    fn says_what_the_copy_says() {
        let mut said = map_words("mp_seatown");
        said.extend([(6, 1), (HUMANS, 2), (SLOTS, 18), (BOTS, 5), (PLAYING, 1)]);
        let row = row(9, &listing(MW3, said), include_bytes!("../playlists_mw3.info"));
        assert_eq!((row.token.get(), row.humans, row.slots, row.bots, row.playing), (9, 2, 18, 5, 1));
        assert_eq!((text(&row.mode), text(&row.map)), ("Team Deathmatch", "mp_seatown"));
    }

    #[test]
    fn a_copy_from_before_shows_its_slots_alone() {
        let row = row(9, &listing(MW3, vec![]), include_bytes!("../playlists_mw3.info"));
        assert_eq!((row.humans, row.slots, row.bots, row.playing), (7, 18, 0, 0));
        assert_eq!((text(&row.mode), text(&row.map)), ("", ""));
    }

    #[test]
    fn a_map_is_a_file_name_or_nothing() {
        for bad in ["mp_<b>", "MP Dome", "mp/../x"] {
            assert_eq!(map_of(&listing(MW3, map_words(bad))), "");
        }
        assert_eq!(map_of(&listing(MW3, map_words("mp_twenty_letters_xx"))), "mp_twenty_letters_xx");
    }

    #[test]
    fn a_long_name_is_cut_between_two_characters() {
        let bytes: [u8; 8] = field("abcdefé");
        assert_eq!(text(&bytes), "abcdef");
    }

    #[test]
    fn names_each_playlist_from_its_own_entry() {
        let file = "name english \"Outside\"\nplaylist 1\nplaylist 10\nname english \"Ten\"\nplaylistCoop 1\nname english \"Coop\"\n";
        assert_eq!(name_in(file, "playlist", 1), None);
        assert_eq!(name_in(file, "playlist", 10).unwrap(), "Ten");
        assert_eq!(name_in(file, "playlistCoop", 1).unwrap(), "Coop");
        assert_eq!(name_in(file, "playlist", 2), None);
    }

    #[test]
    fn world_at_war_s_zombies_are_not_its_multiplayer() {
        let file = include_bytes!("../playlists_waw.info");
        let one = |map: &str| {
            let mut said = map_words(map);
            said.push((6, 1));
            text(&row(1, &listing(0x4156081C, said), file).mode).to_string()
        };
        assert_eq!(one("mp_castle"), "Free-for-all");
        assert_eq!(one("nazi_zombie_factory"), "Nazi Zombies");
        assert_eq!(one(""), "", "a lobby before its match may be either");
    }

    #[test]
    fn black_ops_2_s_zombies_are_not_named_after_its_multiplayer() {
        let mut said = map_words("zm_transit");
        said.push((0, 1));
        let row = row(1, &listing(0x415608C3, said), include_bytes!("../playlists_bo2.info"));
        assert_eq!(text(&row.mode), "");
    }

    #[test]
    fn a_lobby_of_many_is_counted_as_it_is_shown() {
        let full = listing(MW3, vec![(HUMANS, 300), (SLOTS, 300), (BOTS, 300)]);
        assert_eq!(humans(&full), 300);
        let said = row(1, &full, b"");
        assert_eq!(said.humans, u8::MAX, "300 people do not fit a byte, and the most is said");
        assert_eq!(said.slots, u8::MAX);
        assert_eq!(said.bots, u8::MAX);
        let filled_only = listing(MW3, vec![]);
        assert_eq!(humans(&filled_only), 7, "who fills its slots, where it says no number of people");
        assert_eq!(humans(&full), 300, "what the copy says of its people is not changed by the others");
    }
}
