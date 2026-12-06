// OBS adapter: the "Basketball · Replays" dock. It follows the game the linked sources
// show, lists its plays and drives the replay cursor the shot chart, the play-by-play,
// the win probability and the score by period read. UI thread.
#pragma once

namespace bscore::obs {

// From obs_module_load: adds the dock and its hotkeys.
void create_replay_dock();
// When OBS starts closing (OBS_FRONTEND_EVENT_EXIT): stops the dock's feeds and hotkeys
// while Qt and the services still exist.
void shutdown_replay_dock();

} // namespace bscore::obs
