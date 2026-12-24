# Enfusion tools

Tools for making Arma Reforger add-ons and running servers.

- [Duct Tale](#duct-tale) is an MCP server that lets Claude and Codex work in
  Workbench and run the game for you.
- [duct-ops](#duct-ops) starts games, reads logs and manages Workshop add-ons
  from a terminal.
- [reforger-quartermaster and reforger-launcher](#host-a-server) download an
  add-on and host a server with it, on Windows or Linux.
- [game-data-pak](#game-data-pak) lists, extracts and creates `.pak` archives.

## Get the tools

You build them from source, which takes a few minutes. On Windows, install these
first:

- Arma Reforger and Arma Reforger Tools from Steam, plus Arma Reforger Server
  for dedicated servers and Workshop downloads. Keep Steam running and signed in
  when the tools start the game.
- [Git](https://git-scm.com/downloads/win).
- [Rust](https://rustup.rs). Its installer offers to add the Visual C++ build
  tools, which you need too.

Then install [Duct Tale](#install-duct-tale), the
[command-line tools](#command-line-tools) or both.

## Duct Tale

Duct Tale is an MCP server for Claude Code and Codex. With it, your agent can:

- open your project in Workbench, edit worlds, import models and textures,
  compile scripts, press Play and take screenshots
- play your mission, host it, join it and run script in it
- read the game, server and Workbench logs
- find and download Workshop add-ons, and publish updates to your own
- search the game's scripts, prefabs and configs

The agent's Workbench stays off your screen. Ask to see it, and the agent saves
the project and opens it on your desktop.

### Install Duct Tale

In PowerShell, download this folder without the rest of the repository and run
the installer:

```powershell
git clone --filter=blob:none --sparse https://github.com/ShelbyJenkins/milslop
cd milslop
git sparse-checkout set enfusion_tools
cd enfusion_tools
tools\Install-DuctMcp.cmd
```

This puts the server in `%USERPROFILE%\.duct-tale-enfusion\mcp`. To update, close
your Claude and Codex sessions, because they keep the old version running. Then
run `git pull` and the installer again from the same folder.

### Connect Claude Code

Run this once. It covers all your projects, both in a terminal and in the
desktop app's Code tab.

```powershell
claude mcp add --scope user duct-tale-enfusion -- "$env:USERPROFILE\.duct-tale-enfusion\mcp\duct-tale-enfusion-mcp-proxy.exe"
```

If you don't have the `claude` command, or want to share the setup with everyone
on a project, save this as `.mcp.json` in the project's root folder instead.
Claude Code asks before it first uses it.

```json
{
  "mcpServers": {
    "duct-tale-enfusion": {
      "command": "${USERPROFILE}\\.duct-tale-enfusion\\mcp\\duct-tale-enfusion-mcp-proxy.exe"
    }
  }
}
```

### Connect Codex

Add this to `%USERPROFILE%\.codex\config.toml`, with your Windows user name in
the path. The Codex app, command line and editor extension all read that file.

```toml
[mcp_servers.duct-tale-enfusion]
command = 'C:\Users\YOUR_NAME\.duct-tale-enfusion\mcp\duct-tale-enfusion-mcp-proxy.exe'
startup_timeout_sec = 20
tool_timeout_sec = 1200
```

Keep the time limits. Codex otherwise ends a call after 60 seconds, and
Workbench or a server can take longer to start.

### Try it

Start a new session and ask your agent to find your Arma Reforger installation
with Duct Tale. It should name your game, server and Workbench folders. If it
can't, type `/mcp` in a terminal session to see whether the server connected.

The [Duct Tale reference](crates/duct-mcp-enfusion/README.md) describes every
tool.

## Command-line tools

```powershell
cargo install duct-ops-enfusion --locked --features cli
cargo install enfusion-logistics --locked --features cli
```

The first command installs `duct-ops`, and the second installs the other three.
To update, run both again. Add `--help` to any of the tools to see its commands.

### duct-ops

This does most of what Duct Tale does outside Workbench, from a terminal or a
script. Each command prints its result as one line of JSON.

```powershell
# Where Steam installed the game, the server and Workbench
duct-ops status installation

# Play your project's mission
duct-ops game standalone start --gproj C:\Projects\MyMod\addon.gproj

# Warnings and errors from the latest logs
duct-ops logs scan --levels warning,error,fatal

# Find Workshop add-ons
duct-ops addons search --text helicopter

# Download Lift Boost Race and everything it depends on
duct-ops addons download --mod-id 20A292D50A16BAD4

# Unpack the game's scripts, prefabs and configs into folders you can search
duct-ops search prepare
```

The [duct-ops reference](crates/duct-ops-enfusion/README.md#cli-contract) lists
every command.

### Host a server

`reforger-quartermaster` downloads an add-on with everything it depends on.
`reforger-launcher` starts a dedicated server with exactly those files and tells
you when it is ready. This hosts Mil Slop: Everon:

```powershell
$server = "C:\Program Files (x86)\Steam\steamapps\common\Arma Reforger Server\ArmaReforgerServer.exe"

reforger-quartermaster acquire 2B1C8E0B26D77770 --server $server --target C:\MilSlop\workshop

reforger-launcher dedicated --server $server --addons-from C:\MilSlop\workshop `
  --guid 2B1C8E0B26D77770 --mission "{E1E0473456077775}Missions/MS_Everon.conf" `
  --profile C:\MilSlop\profile --name "My server" --max-players 32 --battleye `
  --bind-address 0.0.0.0 --bind-port 2001 --visible --keep-running
```

Players connect over UDP port 2001, so open it in your firewall and forward it
if you host behind a router.

Both programs also run on Linux. There, `--foreground` in place of
`--keep-running` lets a service manager or container run the server.

### game-data-pak

```powershell
game-data-pak list data.pak
game-data-pak read data.pak Prefabs/Example.et Example.et
game-data-pak extract data.pak C:\Unpacked
game-data-pak pack MyFolder my.pak
```

It never overwrites a file or folder that already exists.

## Rust libraries

The tools are built on these crates:

- [enfusion-logistics](crates/enfusion-logistics/README.md) finds
  installations, reads archives, queries the Workshop and launches the game.
- [enfusion-workbench-client](crates/enfusion-workbench-client/README.md)
  controls an open Workbench. Its `enfusion-workbench` program runs single
  Workbench commands from a terminal.
- [enfusion-connector](crates/enfusion-connector/README.md) passes messages and
  files between a running game or server and a Rust program on the same PC.
- [duct-fleet](crates/duct-fleet/README.md) coordinates access to shared processes.

To work on them, run Cargo from this folder so it finds the linker setting in
`.cargo`. The ordinary tests don't start the game or Workbench. The `Run-Live`
scripts in `tools` do.

```powershell
cargo test --workspace --all-features --locked
```

## License

[Community Code License](license.txt)
