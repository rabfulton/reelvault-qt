# ReelVault

A native Qt 6 application for browsing and launching your local film collection. Requires a TMDB API key to fetch film details.

![ReelVault screenshot](screenshots/screenshot.png)

## Features

- **Poster Grid:** Browse your film collection with cover art scraped from TMDB
- **Metadata:** View cast, crew, ratings, plot summaries, and TV season episodes
- **Filtering:** Filter by genre and year
- **Sorting:** Sort by title, year, rating, date added
- **External Player:** Launch films in your preferred video player
- **Manual Matching:** Fix incorrect matches by title, IMDb ID/URL, or TMDB ID/URL
- **Color Schemes:** 11 built-in themes (Follow System, Midnight Dark, Clean Light, Cappuccino, Deep Forest, Tokyo Night, Nord, Gruvbox Dark, Dracula, Solarized Light, Latte Cream)
- **Seamless Compatibility:** Uses the same `~/.config/reelvault/config.ini`, `~/.config/reelvault/library.db`, and `~/.cache/reelvault/posters` format as the original GTK3 version

## Installation

### Arch Linux (AUR)

- Package: https://aur.archlinux.org/packages/reelvault-qt

Using an AUR helper:
```bash
yay -S reelvault-qt
```

### Debian/Ubuntu (.deb)

Download the `.deb` from GitHub Releases, then install it:
```bash
sudo apt install ./reelvault-qt_*.deb
```

### Fedora/RHEL (.rpm)

Download the `.rpm` from GitHub Releases, then install it:
```bash
sudo dnf install ./reelvault-qt-*.rpm
```

## Running

```bash
reelvault-qt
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

The search bar supports `key:value` tokens (prefix any token with `-` to exclude it) combined with plain text:

- **Title & Plot:** `title:dune`, `plot:"time travel"`, plain text searches the title
- **Year & Decade:** `year:1999`, `year:1990-1999`, `year:>=2015`, `year:<1980`, `year:90s`, `decade:80s`, `decade:1990s`
- **People & Genres:** `actor:"Jason Momoa"` (or `cast:`), `director:"Denis Villeneuve"`, `genre:sci-fi`, `genre:comedy`
- **Rating & Runtime:** `rating:>=8`, `rating:8+`, `rating:7-8.5`, `runtime:<90`, `runtime:<=1h45m`, `runtime:90-120`
- **Library Management:** `type:movie` / `type:tv`, `status:unmatched` / `status:matched` / `status:manual` (or `is:unmatched`, `is:tv`), `path:4k` (or `file:`), `imdb:tt0133093`, `tmdb:326`

Examples:
```text
actor:"Jason Momoa" dune
director:villeneuve decade:2010s rating:>=7.5
genre:sci-fi runtime:<2h -type:tv
status:unmatched path:Series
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
./reelvault-qt
```

## License

MIT
