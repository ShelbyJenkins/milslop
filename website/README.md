# Mil Slop website

The public site for the Mil Slop servers. It is a Dioxus app styled with Tailwind, pre-rendered to static pages and published to GitHub Pages.

## Develop

Needs the `wasm32-unknown-unknown` target and `dx`, the Dioxus CLI.

```sh
rustup target add wasm32-unknown-unknown
cargo binstall dioxus-cli@0.7.12
dx serve
```

`dx` compiles `tailwind.css` into `assets/tailwind.css` on every build and downloads the Tailwind CLI the first time. The generated file is committed so `cargo check` works without `dx`.

`index.html` is the page shell, holding the fonts and site-wide meta tags. Each page sets its own title and link-preview text with `PageHead`. `dx` substitutes its placeholders (`{app_title}`, `{base_path}` and the like) and the first closing head tag as plain text, so keep them out of comments there.

## Servers

Edit [public/hosts.json](public/hosts.json) in display order. Use the exact in-game name and public IPv4 with its game port. Remove a row to unlist it. Run `tools/Publish-Servers.cmd` to publish just that file after the first full website deployment.

```json
[
  {"name": "Example", "address": "203.0.113.24:2001", "lobbyId": "d8305481-800e-4515-bd34-4b7ef6bc2454"}
]
```

Every public listing requires `lobbyId` for the **Join server** button. After each registration, find the exact name in the [server directory](https://api.reforgermods.net/v2/servers?search=milslop). Verify the current IP, game port and Direct Join code at `https://api.reforgermods.net/v2/servers/{id}`, then use the `server.id` UUID. If it is missing, wait for the directory to refresh before publishing.

For a locked server add `"password": true`. Never put a password in this public file.

Each server has its own address, which opens its join steps: `/#` and its name in lowercase with a dash for each run of other characters, so `/#example` here. Renaming a server changes its address. Two names that give the same address, or `servers`, stop the list from loading.

The page reads the list once on load. It does not check game availability.

## Arena art

`assets/arenas` holds copies of the add-ons' `UI/Textures/LoadingScreens` images, cropped to 16:9 and at most 1920 wide. `src/arenas.rs` repeats each arena's start message text, font size and alignment. Update both when the game changes them.

## Deploy

```powershell
./tools/Publish-Website.ps1
```

Run from the revision that passed the Website check. The script rebuilds the site and replaces `gh-pages` with one commit.

`dx` copies everything in `public/` to the site root. `public/CNAME` holds the custom domain, and the site is built for the root of that domain. Pages drops the domain from its settings when a publish leaves the file out, so the script refuses to run without it.

`dx build --ssg` renders every static route in `Route` to `<route>/index.html`, so `/systems` answers with its own page. Pages serves `404.html` for any other address, and the script makes it a copy of the rendered home page, which routes to Not Found once loaded.

## Links

The Discord and Workshop links are constants in `src/main.rs`. A link left as `None` is hidden.

The footer's social accounts are `SOCIAL_LINKS` in the same file. A `None` address shows the name without a link.
