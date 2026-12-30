# mw2-relay in a container: a static binary on an empty image.
#
#   docker build -t mw2-relay relay/
#   docker run -d --restart unless-stopped -p 3074:3074/udp -e MW2_RELAY_PASSWORD=secret mw2-relay
#   docker run -d --restart unless-stopped -p 3074:3074/udp mw2-relay --public
#
# The binary holds the playlists of the release it was built from, what each
# title's Find Game offers (playlists*.info here); a file mounted in the
# container and named with --playlists replaces a title's, and --no-playlists
# leaves each copy the ones it was built with. It runs as nobody, on an
# empty and read-only file system if asked (--read-only --cap-drop ALL).
#
# The release workflow builds it for amd64 and pushes it to
# ghcr.io/paulcombal/mw2-relay, tagged with the release.
FROM rust:1.97-alpine AS build
WORKDIR /src
COPY Cargo.toml Cargo.lock playlists*.info ./
COPY src src
RUN cargo build --release --locked && cp target/release/mw2-relay /mw2-relay

FROM scratch
COPY --from=build /mw2-relay /mw2-relay
USER 65534:65534
EXPOSE 3074/udp
ENTRYPOINT ["/mw2-relay"]
