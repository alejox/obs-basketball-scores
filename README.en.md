# AC Basketball Scores

Native OBS Studio plugin that shows **a live basketball game**: the score with team logos, a shot chart on the court, live play-by-play, team stats, win probability and the standings. Made for reaction streams: your audience follows the game through data, without the footage.

[Español](README.md)

## Features

- **League → Game**: NBA, WNBA, NBA G League, NCAA (men's and women's), NBL Australia, FIBA, Olympics and NBA Summer League.
- **Live now**: "🔴 Live now (all leagues)" lists only the games being played right now, with their league. Games at half time or between quarters stay listed.
- **9 sources**, each separate under "Sources → +": Scoreboard (6 designs), Shot chart (top-down or arena perspective, with the ball flying to the rim), Live play-by-play (in Spanish when OBS is in Spanish), Game stats, Score by quarter, Win probability, Game leaders (with photos), Standings and Today's results.
- **Replays dock** (**View → Docks → Basketball · Replays**): go back to any play and the Shot chart replays it with the ball flying to the rim, while the Play-by-play, Win probability and Score by quarter go back to that moment with the score as it stood. First, previous, replay, next and LIVE buttons; a game line split into quarters with the threes marked (click a moment); All, Baskets, Threes, Misses and Blocks/Steals filters; ball speed; automatic replay of every three and of the baskets of the last 2 minutes (back to live after 8 s); optional "REPLAY · Q4 1:32" mark; hotkeys in **Settings → Hotkeys**; and the Ko-fi button.
- **Linked sources**: change the game in one source and every linked one follows.
- **Updates itself** and shows what each version brings.

## Install

Download your platform's file from [Releases](https://github.com/alejox/obs-basketball-scores/releases) and follow `INSTALL.txt`. Then in OBS: **Sources → + → Basketball · …**.

## Data

Scores, plays, logos and photos come from ESPN's public API; no key or account needed. The API is unofficial and may change without notice. The shot chart shows where each recorded shot was taken; it is not the ball's real movement.

Is it useful? [Buy me a coffee on Ko-fi](https://ko-fi.com/alejoxcode).

GPL-2.0, like OBS Studio.
