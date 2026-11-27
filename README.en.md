# AC Basketball Scores

Native OBS Studio plugin that shows **a live basketball game**: the score with team logos, a shot chart on the court, live play-by-play, team stats, win probability and the standings. Made for reaction streams: your audience follows the game through data, without the footage.

[Español](README.md)

## Features

- **League → Game**: NBA, WNBA, NBA G League, NCAA (men's and women's), NBL Australia, FIBA, Olympics and NBA Summer League.
- **Live now**: "🔴 Live now (all leagues)" lists only the games being played right now, with their league. Games at half time or between quarters stay listed.
- **9 sources**, each separate under "Sources → +": Scoreboard (6 designs), Shot chart (top-down or arena perspective, with the ball flying to the rim), Live play-by-play (in Spanish when OBS is in Spanish), Game stats, Score by quarter, Win probability, Game leaders (with photos), Standings and Today's results.
- **Linked sources**: change the game in one source and every linked one follows.
- **Updates itself** and shows what each version brings.

## Install

Download your platform's file from [Releases](https://github.com/alejox/obs-basketball-scores/releases) and follow `INSTALL.txt`. Then in OBS: **Sources → + → Basketball · …**.

## Data

Scores, plays, logos and photos come from ESPN's public API; no key or account needed. The API is unofficial and may change without notice. The shot chart shows where each recorded shot was taken; it is not the ball's real movement.

Is it useful? [Buy me a coffee on Ko-fi](https://ko-fi.com/alejoxcode).

GPL-2.0, like OBS Studio.
