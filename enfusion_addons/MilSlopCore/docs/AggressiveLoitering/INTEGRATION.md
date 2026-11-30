# Aggressive Loitering Integration

Core supplies AL's mode factory, lifecycle adapter, and Workbench preview
suppression alongside the mode itself, without depending on a terrain or
another mode.

A world that places an AL matchup composes AL's runtime components in its
game-mode prefab. The world owns its matchups, team/loadout choices, and
configuration; the adapter supplies the world root's server pacing to AL, and
each matchup's rules apply when it is selected.

AL reads the host's `MS_MatchContext` and returns `MS_EOperationStatus`,
`MS_MatchResult`, and `MS_ModeJoinInProgressState` directly. AL fills the
shared result and join-state payloads; the adapter coordinates the
bot-provider handoff.

After AL finishes its existing combat placement and start delay, the host turns
the match live and the shared gameplay environment starts. It triggers any
authored straight-wall movement, starts sea and weather effects, and records
the match-start environment, in that order. Rainbow Veil still owns the
movement settings, delay and traversal. Completion and teardown retain their
existing ordering.

AL's bot provider is attached to the optional `MS_BotIdentityConsumerComponent`
during preparation and detached after teardown. Preview integration suppresses AL startup while
the shared Workbench environment preview is requested.
