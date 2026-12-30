# ReelVault

A native Qt 6 application for browsing and launching your local film collection. Requires a TMDB API key to fetch film details.

![ReelVault screenshot](screenshots/screenshot.png)

## Features

- **Poster Grid:** Browse your film collection with cover art scraped from TMDB
- **Metadata:** View cast, crew, ratings, plot summaries, and TV season episodes
- **Filtering:** Filter by genre and year
- **Sorting:** Sort by title, year, rating, date added
- **External Player:** Launch films in your preferred video player
- **Manual Matching:** Fix incorrect matches or identify unrecognized films
- **Seamless Compatibility:** Uses the same `~/.config/reelvault/config.ini`, `~/.config/reelvault/library.db`, and `~/.cache/reelvault/posters` format as the original GTK3 version

## Running

```bash
reelvault
```

On first run, open **Settings** to:
1. Enter your TMDB API key (get one free at https://www.themoviedb.org/settings/api)
2. Add your film library directories

The config file and database are stored in `~/.config/reelvault/`:
- `~/.config/reelvault/config.ini`
- `~/.config/reelvault/library.db`

You can also set the TMDB metadata language in **Settings** using a locale code
such as `en-US`, `es-ES`, or `fr-FR`. If left blank, ReelVault defaults to
`en-US`.

## Advanced Search

The search bar supports simple `key:value` tokens:

- `actor: Nick` or `cast:nick` (search cast/actors)
- `plot: kidnapping` (search plot/overview text)
- `title: dune` (search title explicitly)

You can combine tokens and plain text. Plain text searches the title.

Examples:
```text
actor:"Jason Momoa" dune
plot:"time travel"
title: alien
```

## Building From Source

### Dependencies

- Qt 6 (`Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `Qt6Network`, `Qt6Svg`)
- SQLite 3
- CMake (>= 3.16) and a C++17 compiler

#### Arch Linux
```bash
sudo pacman -S base-devel cmake qt6-base qt6-svg sqlite
```

#### Debian/Ubuntu
```bash
sudo apt install build-essential cmake pkg-config qt6-base-dev libqt6svg6 libsqlite3-dev
```

#### Fedora
```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config qt6-qtbase-devel qt6-qtsvg sqlite-devel
```

### Build

```bash
make
```

Or using CMake directly:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### Test

```bash
make test
```

### Run

```bash
./reelvault
```

## License

MIT
