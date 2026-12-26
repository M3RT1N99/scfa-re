# Client-server games

In a server game one machine runs the only simulation and every player's game shows what that server sends ([the dedicated server plan](../../README.md), `src/server`, `src/remote`). A lockstep game runs the whole simulation on every player's machine and waits for the slowest. This page covers three parts of server games: where the games are listed (the master server), who may host them, and how a player's own units feel responsive although the simulation runs elsewhere.

## The master server

The control service (`tools/cmd/control-service`, [CONTROL_SERVICE.md](CONTROL_SERVICE.md)) is the master server. It runs on our Kubernetes cluster at `scfare-master.draiget.dev` (the older name `c2s-scfa.draiget.dev` stays for games already released). It is never in a game's path: it lists hosts and games, signs players in with their FAF account, places lobbies and passes requests on.

Two kinds of host appear in its list:

| Kind | What runs the game | How it gets listed |
|---|---|---|
| Dedicated host | `server-host` on a server machine, one `server` process per lobby | in the service's configuration, or registered by its operator with an operator key and renewed every heartbeat ([CONTROL_SERVICE.md](CONTROL_SERVICE.md) "Registration") |
| Player-hosted game | a player's own game starts the `server` program next to itself and joins it like any other player | listed by that player's game under `/api/v1/games` with the player's FAF sign-in, renewed every heartbeat |

An entry that misses three heartbeats is dropped, so a host that crashed or lost its network leaves the list 45 to 53 seconds after its last heartbeat at the default heartbeat of 15 seconds (the service checks every half heartbeat).

A player-hosted game runs the whole simulation on the host player's machine, so that player could in principle read what the fog of war hides. Tournaments and rated games therefore stay on dedicated hosts; player-hosted games are for ordinary lobbies, where they replace lockstep's wait for the slowest player with one machine's pace.

### Hosting on your own PC

In the launcher's Create game window, "On my PC" (shown when a master server answers and the game was built with server mode) hosts a game this way (`src/online/HostedGame.cpp`, `FafOnline_HostServerGame`):

1. The game writes a match file into its data folder (`hosted/match.lua`): the host in seat 1 with a host's powers in the lobby (`MatchLobbyControl = 'player'`), one open seat per other player, each with its own random token.
2. It asks the router to forward UDP port 27300 to this PC (`src/online/PortMapping.cpp`, on libplum: PCP, which includes NAT-PMP, then UPnP-IGD). It then starts `server_x64.exe` (`server` on Linux) from its own folder as a child process, on the game files it has loaded, listening on UDP port 27300 over IPv4 and IPv6. The server's output goes to `hosted/server.out`. Closing the game ends the server.
3. Before the first listing it waits up to 10 seconds for the router's answer and asks two public STUN servers (Google's and Cloudflare's) which outside address this PC's datagrams leave from (`src/online/HostReach.cpp`). It lists the game on the master server with the open seats' join lines and the join code, if one was given, at the address the STUN servers agree on and the outside port the router forwards. When neither is known the address is sent as `:27300` and the master fills in the address the listing came from. The address and port stay as first listed, since claimed seats are matched by their join line.
4. Once the server's log says its lobby is open, the game joins it over `127.0.0.1` like any other player.

Other players see the game in the launcher's games list and join it there: their game claims a seat from the master (with the code, if the game has one) and connects with the join line it gets. The listing is renewed every 5 seconds while the lobby waits and every heartbeat once the game runs, and is taken off when the server ends.

The host can change the map while the lobby is open, as in any lobby (the server runs with `--host-maps`, [SWITCHES.md](../reference/SWITCHES.md)). The host's game tells the server each map its lobby changes to:

- When the server can play it, the game is on that map. The list shows it from the next renewal on, and a host that takes over starts its lobby with it. A map the host downloaded or generated after the server had started is mounted when it is picked.
- When it can't (it doesn't have the map, it is no skirmish map, it has too few start spots), the host's lobby says so and why at once. A launch with it is refused with the same reason.

The seats stay as the game was opened with. A game opened for two players takes two on a larger map too, and one opened for eight goes on offering all its seats in the list on a map for two. FAF's lobby makes observers of the players past the new map's slots, and a server's game has no observers from the lobby: whoever has no slot at the launch is out of the game. The host's lobby says so when more players are in it than the map has start spots.

When the lobby's time runs out without a launch, the players who are in start on the picked map, or on the one the game was opened on when they are too many for it. A game that goes on from a save is played on the save's map.

The host's router has to let UDP port 27300 through to the host's PC. The game asks it to (`net_PortMapping`); a router with UPnP or NAT-PMP turned off needs a port forward made by hand. While the game server starts, the launcher's footer says what the check found (`FafOnline_HostedGame().reach`, `reachCause` and `reachPort`, worded in the player's language), and the log has an `ONLINE: hosted game:` line for each answer:

| `reach` | What it means |
|---|---|
| `open` | the router forwards the port, or the PC has a public address itself (a firewall on the PC can still block players: nothing outside sends to the port to check) |
| `closed` | the router didn't open the port itself; a forward made by hand still works, and the line says so |
| `behind` | the router forwards it, but its outside address is a private one (another router in front), a carrier-grade NAT one (the 100.64/10 range, shared between the provider's customers) or not the one the STUN servers see: a forward on the home router doesn't help; the line points to a game on our servers |
| `unknown` | nothing answered |

The host's game joins its server once this is known, and stays 5 seconds longer on a warning so it can be read. A router that takes only permanent UPnP leases gets one; the game removes it when hosting ends, but a game that crashes leaves it on the router until the router restarts or the port is mapped again. A game behind a carrier-grade NAT can't be hosted this way; issue #802 tracks hole punching for that case.

## Own units on the client

A server-mode client runs no simulation. A view of beat `B` leaves the server, crosses the network, and waits in the view buffer (`src/remote/client/InterpBuffer.h`), which keeps the display a few beats behind the newest view so a late view doesn't freeze the picture. An order goes to the server and is applied at a later beat. Without prediction, a click moves a unit only after the round trip, the server's beat, the unit's own start (a commander turns on the spot first) and the buffer's depth (measured below: 0.7 s on a LAN, 1 s at 100 ms each way).

`net_ClientPredict` (on by default) shows the player's own units where the server will have them when an order given now takes effect, as Source-engine games do with the local player. Everything else, enemies and allies included, stays on the display's beat.

### The model

- The **lead** `K` is the view buffer's depth, plus how far past the newest view a command sent now goes in, plus how many beats the unit takes to act on it. The server answers every command with the beat it applied it at (`CommandAnswer`); the client keeps the last 32 answers and uses their median (the lower of the two middle ones). An answer more than 20 beats late waited out a stalled link and isn't counted: it says how long the stall was, not how long an order takes now, and every order given into one stall comes back so. Before any answer it assumes 3 beats, and while it holds fewer than three answers that guess counts as one more. After a cut link, the one answer that waited out the cut (65 beats late in a test) used to set the lead alone.
- The sim starts a move a few beats after the order goes in (a path search, the steering's first turn). The client measures that **reaction** for every predicted order, from the beat the order went in to the first view where the unit's step or facing changes (by a fifth of a full-speed step or 10 degrees). It uses the median of the last 9, and before any is measured it assumes 2 beats. A predicted move starts that many beats after its order's beat, so the move shows at the click and the server's own start matches it.
- Each own unit is shown at beat `D + K`, where `D` is the display's beat:
  - up to the newest view `N`, from the server's data, which is exact;
  - past `N`, carried on from the unit's state at `N`. While the data holds an order but doesn't show the unit acting on it yet (at most 10 beats), the prediction runs from the unit's state just before the order's beat instead. So a unit that was already walking turns at once and isn't carried straight on until the server's turn arrives.

    A move order the data doesn't hold yet steers the unit towards its target with its blueprint's `MaxSpeed`, `MaxAcceleration`, `MaxBrake` and `TurnRate`. Each is taken times the unit's own multiplier as the views carry it (speed; acceleration, which scales the brake too; turn). So a unit a buff or an upgrade made faster or slower is led at its own pace, as the sim's steering moves it. A unit moves while it turns, slowing when the target lies behind it, and brakes to stop at the target. Without such an order the unit keeps the last beat's motion and stops at the target of its last order.
  - Issue #795: the server sends each player the routes its own land units' navigators follow (the twelfth lane of a view, `src/remote/wire/PathLane.h`): the corners of the route from the point the unit steers at, at most 16, sent when they change. A unit keeping its place in a formation gets none: that place moves with the formation every few beats, so it would go again each time, and the unit doesn't stop there; it is carried on as before.

    Past `N`, two kinds of unit steer from corner to corner with their blueprint's motion and brake by the distance left along the route: a unit whose order the data holds, with a route the server sent after that order went in, and a unit no order of this client's moves. They don't carry on, or steer straight at the order's point through what stands in the way.

    It does so while the data shows it following the route: heading within 45 degrees of the route's next corner, turning towards it, or getting going. A unit the server moves some other way, as a fast unit circling in a group or one pushed in a crowd, is carried on by its own motion (`SPredictConfig::routeWhileFollowed`). The rule was measured with the server probe's `--predict-variants` on the same games. On three games of a 17-unit group it lowered or kept the 95th-percentile error (1.62 to 1.51, 1.18 and 0.87 to 0.85 world units). It lowered the mean in one (0.429 to 0.413) and kept it in the others, with the worst error up to 0.14 higher. A single commander's turn and quick re-orders were unchanged.

    The rule doesn't judge a unit before the data shows it acting on its order, while it gets going, or just past a corner whose next leg bends away. A unit it finds off the route is carried on, never sent back to the guessed route or straight at the order's point.

    A move order the data doesn't hold yet goes by a route the client guesses when the order is given (`src/remote/client/PredictRoute.h`). The guess is a search on the map's cells, from the unit's place to its point, round the blocking terrain, slopes and water the map has and the structures the client holds. The route is straight when nothing is in the way, goes to the nearest reachable cell when the point is shut in, and goes on for the point when the search, at most 4000 cells, runs out first. A structure takes the layers of its footprint at the cells the sim marks for it (its blueprint's occupy rects, or else its footprint). A unit's test is the sim's: the ground's caps at its origin cell, less the layers taken there. The server's route for the order replaces the guess once it comes. Structures the client doesn't see (under the fog) and other units are not in the guess.
- What an order starts on screen at the click: a move (`Move`, `FormMove`, `AggressiveMove`, `FormAggressiveMove`) or a patrol to a ground point; an order towards a target (an attack, a build, a reclaim, a repair, a capture); and a Stop.

  It does so for the units it is the next thing to do for. When it replaces their orders, those are all of them. For an order added with shift, they are the units whose queue the views show empty and that hold no order of this client's. The views show a queue about a second late, so a quick second click still finds it empty.

  An order towards a target starts as a move does: the unit turns to the target and sets off for the point where it comes into reach. For an attack the reach is the longest range of its weapons that fire by themselves. For the others it is `MaxBuildDistance` plus its own size and the target's (the longer side of the footprint, or of a unit's skirt), as the sim's range gates add them.

  A unit the sim refuses the order for (one that can't build, reclaim, repair or capture: the tanks in a selection sent to a wreck) keeps what it was shown doing. That point, and a patrol's, is only steered at until the data shows the unit on its way, since where it ends is the sim's to say. A unit in reach already isn't moved. One the server hasn't moved by the measured reaction plus 3 beats (a target in reach of another weapon, one it can't get to) is taken back to the data.

  On an attack-move or a patrol the sim may keep a unit where it is: an engineer first reclaims the nearest thing in the area it searches (its `AI.GuardScanRadius` to each side of its way and past both ends), and a unit with an enemy near stays to fight. The client knows the first case when the order is given (`src/remote/client/FirstTargets.h`). An engineer with something reclaimable in reach isn't moved, and one whose nearest lies further off starts towards that, as for a reclaim order. As in the sim, commanders don't search on an attack-move, a tree or a wreck counts only for a resource whose store isn't over three quarters full, an enemy's unit that stands still counts too, at half its squared distance, and nothing outside the playable area or a no-rush circle does. Left out is what the client leaves to the data: a damaged ally an engineer repairs when both stores are nearly full, and anything under the fog. For those, and for a unit that stays to fight, a unit the server hasn't moved by the measured reaction plus 3 beats is taken back to the data, as for a target.

  Before, engineers reclaiming in a forest and sent on an attack-move were drawn driving off towards the click for a second and then sliding back, while the server's never moved: 1.0 units on average with 50 ms each way and 1.9 with 150 ms, on a live server. With the rule those same games drew them away 0. In the game client (three games each, 50 ms each way), 34 of 90 engineers slid back over 0.3 units after an attack-move before, 5 of 90 now. `scfa_server_probe --order-kind attack-move --spawn-in-trees 1` plays it; spawn storage buildings too, since a game starts with full stores, at which the sim leaves trees alone.

  Any other order that replaces a unit's orders (a guard, a transport order, an upgrade) takes the unit off what was predicted for it: from the order's beat it goes by the data's motion instead of on to an old move's point. An order queued behind others changes nothing on screen until the server gets to it.
- A Stop is predicted too: the unit brakes along the way it goes, at its blueprint's `MaxBrake` (its acceleration when it has none), as the sim's steering does once the order is gone. Without this a stopped unit ran on for the beats it is led (1.2 world units for a unit at 3 units per second led 4 beats) and was then drawn back. Three things in it follow what a live server showed:
  - The sim runs a Stop on the tick after the beat it goes in, and that tick's view has the unit two braking steps on (0.29 units for a commander whose full step is 0.17); every later beat is one step. The prediction makes one braking step a beat from the same beat on, so the shown unit never lurches on the click: it is a beat behind the sim's while it brakes and rests at the same place.
  - The data's own steps are not carried on through a stop. Carried on, the double step read as the unit speeding up: the shown unit jumped 0.43 units in a tick, went 0.14 past the place the server rested it and was drawn back.
  - A unit with another in its way when the Stop comes (a group's unit, mostly) is stopped by the sim's steering as for a collision: at twice the brake, one step a beat from the first. So it rests in less than half the way (0.68 units instead of 1.53 for a tank at 0.34 units a beat). Which of the two the sim picks comes out of its collision check on the tick after the Stop, so nothing in the views before tells. The first view after the Stop does: it holds one step shorter than the pace before, where the usual stop's holds two. From that view on the prediction brakes the unit as hard.
  - Places come rounded to 1/64 unit, so one step is known to a 64th only, and a brake worked out from it rests the unit up to a sixth of a unit off, differently each view. The pace the unit brakes from is the mean of its last steps while they agree (at most four).
- Aircraft that don't fly on wings (gunships: a blueprint with `Air.CanFly`, without `Air.Winged`, that carries nothing) are flown by the sim's rule for them instead of the ground model.

  Each beat such an aircraft wants the velocity towards its point as long as the distance to it, at most its top speed (`Air.MaxAirspeed` times its speed multiplier). It accelerates by `Air.KMove` times that, less its velocity times a damping (`KMove` at top speed, more as the wanted speed drops, at most `Air.KMoveDamping`). Its place moves by the mean of the beat's two velocities. An aircraft already flying acts on a new order from the beat after it goes in.

  A Stop flies it at the place one second of its flight ahead of where the Stop found it, so it brakes into that place. Its speed is read from the last views that came. With one missing, the way between two is flown over the beats between them. After more than three missing beats (a link cut) it is shown where the newest view has it until the next one tells.
  - An aircraft is led only while it is under way on a plain move or a Stop of this client's. It gets its own share of the lead `K`, which starts once it flies at a quarter of its top speed. The share ends when it has come to rest, 12 beats after a Stop, or on an order the client doesn't predict.

    A formation move (what the game's click on a group sends once the formation has settled), an attack-move and a patrol are such orders. In a formation the aircraft flies at its place in the formation, which moves at the formation's pace. On an attack-move it circles what it meets. On a patrol it turns back before its point. While its share is 0 the aircraft isn't the predictor's at all, and the game draws it from the data as it draws a unit that is never led.

    From rest the sim holds an aircraft back for a second or more (a take-off, an aircraft at rest drifting to its place), so led from the click it started on screen and was drawn back 0.6 units; it starts as the data shows it.
  - The share grows and shrinks a quarter of a beat a tick, so the drawn aircraft flies a quarter faster or slower for a second or two instead of jumping. Beats without game time that come between the display's beat and the one shown ahead (a pause beginning or ending) change the share by as many at once, so the beat the aircraft is drawn at goes on one a tick.

  The stop's prediction ends once the unit has had the time to brake from its full speed (10 beats at least), or as soon as the data shows the unit speeding up again. That is an order the client doesn't predict (an attack, a patrol, a queued move), a script, or a transport. From then on the unit follows the data, and the server's route when it gets one.
- A unit standing on the end of the server's route has arrived and stays there. Before, a unit the data brought onto the end at full speed was drawn past it by the beats it is led, for one tick.
- A group keeps its shape around the click: each unit's goal is the target plus its offset from the group's middle, pulled in to a radius of 2.5 units times the square root of the group's size. The server's formation then corrects the details.
- Land units stand on the terrain the client holds; other units keep the height in the data.
- The body goes with them. A unit's mesh is drawn from its pose's bones, placed by the pose's own world transform. So each led unit gets copies of its poses placed where it is shown. The copies have the bones of the beat it is shown at when the view buffer already holds that view, else those of the newest view that has the unit. Its walk animation runs on the led beat as far as the data goes, and whatever sits on its bones (build and weapon beams, muzzles) starts from where it is drawn. In a game through 100 ms of lag each way, 98 % of the poses shown came from a view ahead of the display. A unit that stands still is led only while its bones move (an arm raised to build, a turret turning). Its first led pose blends on from the pose the screen showed before, so the bones the views ahead already hold are reached over one tick, not in one frame. The other end is the same: a unit no longer led stays in its led pose until the data's next pose, which blends on from it.
- The legs go with them. A led unit stands at a place the data reaches beats later, so its bones can still stand while it walks on the screen, or still walk after it stopped. The sim plays a walking unit's `Display.AnimationWalk` at `AnimationWalkRate` times its speed over `MaxSpeed`, so the clip's time is the distance walked times `AnimationWalkRate / MaxSpeed`. The client keeps that time for the screen from the led steps and for the data from the views whose bones it shows.

  When the two differ, it moves the clip on the pose's bones: the clip starts with the unit's first led step and stops with its last. Once the data walks too, the screen's legs run at no less than half and no more than one and a half times their pace until the two times agree, so they never jump; then the data's bones show as they are. Units with an idle animation (`Display.AnimationIdle`) and units without a walk clip are left to the data.

### Corrections

New knowledge changes where a unit should stand: a view showing the order went in a beat later than guessed, a path around a cliff, a unit blocked by another. Each display tick the client works out again where the unit should have been on the previous tick; the difference from what it showed becomes an offset that fades with a time constant of `net_ClientPredictSmoothMs` (150 ms by default). The unit therefore never jumps; it slows down or catches up for a moment.

A correction that lengthens the drawn step adds at most half of the unit's own step. A unit on its way, whose order's point is still a few steps off and whose server data still shows it going the way it was drawn going, slows on screen to no less than half of the last tick's step. A new order makes the server slow a walking unit for a few beats, and the prediction, running ahead of the newest view, carries that change of pace on; without this the unit stopped dead or stepped back on screen.

A change of the lead is handled the same way. Issue #795: on the move the drawn facing turns towards the drawn step at no more than the unit's turn rate. While the prediction moves the unit, the drawn step points no further off that facing than 10 degrees, or than the prediction's own step points off its own facing (a hover unit drifting, a unit pushed in a crowd).

A new view can turn the drawn path faster than the unit turns, and the unit then slid sideways while its facing caught up. The part of the step it may not draw yet stays in the offset and is drawn once it faces that way. A unit the prediction holds still and a step that goes back past the unit's side are drawn as before: holding those left units turning on the spot, far from where the server had them. The offset holds back at most a second of the unit's full-speed travel; the rest of the step is drawn as it comes. A correction longer than 12 world units (a teleport, a unit dropped from a transport) is applied at once.

A refused or dropped order removes its prediction, and the unit eases back to where the server keeps it.

While the game stands (a pause, the game over) the server's beats keep coming without game time: the views say so (their state lane, below). Every led unit then holds the place it is drawn at and goes on from there when the game does. The predictor counts its beats in game time for this. A beat the sim didn't tick takes none, so the data it predicts from has no standstill in it. An order given during a pause starts on screen on the tick the game goes on, as a click in a running game does: the server takes it in at once, and the sim acts on it from the first beat that ticks. Carried on from the data, which holds the units still, they rolled back to the server's place when the pause began (by the lead: 1.2 units in the test) and ran at one and a half times their pace to catch up when it ended. Source-engine clients likewise don't extrapolate while paused.

Everything else on the screen stands on the display's beat, and when the next view is late the view buffer makes up to two beats up (`net_ClientExtrapolateBeats`). A view that is late because it is the first of a pause was the bad case: the made-up beats carried every moving unit on, and the paused view drew them back. A pause this client asked for is known before its view. For 1.5 seconds after the request, or until a view shows the game paused, no beat is made up and the picture waits for the view. The driver's buffer line counts the frames it waited. A pause another player asks for is known only from its view, so up to two made-up beats can still come before it, eased back in one tick as after any late view.

The display's clock follows the server's own pace, measured from the stamps of its last 30 views. A server that runs under the game speed (a loaded machine, a host waiting for its players) sends fewer beats a second than the speed says. A display that kept to the speed ran ahead of the views: each beat on the screen was made up and its view applied late (at 93 % of the speed, 1777 of 1800 beats in the display model; none with the pace followed). The pace is a rate of its own on the session's clock, from half to 1.25 times the game speed, so it isn't held to the 15 % by which the depth is steered (`wld_SkewRateAdjustMax`). Under a server slower than half the speed the picture waits for views. The gap across an outage on the link measures nothing: the views after it may be another host's, stamped by another clock (a reconnect, `/fallbackserver`). What was measured before holds until the next views replace it. One short stall of the server (0.4 s in the display model) stays in the measure for its 30 views. The display gives the lost time up over them, 12 beats made up against 36 without the pace, and stands up to a beat further behind for some ten seconds.

A led unit's legs and its shots count the same way. The walk clip's time stands through beats without game time. The sim's clip stands mid-stride there; read as a unit that stopped, its time went back to 0 and the legs jumped when the game went on. A shot's fading lead doesn't fade while the shot stands.

Which beats had no game time the server says itself: the state lane of a view (`src/remote/wire/BeatState.h`) names who paused the game and has a bit for whether the sim ticked, in every beat that isn't a plain running one. Earlier clients worked it out from two marks (the pause's name, and an effects lane marked as not ticked), and two cases read wrong. A beat stepped by hand ticks while the game is paused and was taken as standing. A beat after the game is over that re-sends effects was taken as ticking. A client still reads the two marks from a server that doesn't send the bit, and an older client reads the lane's first number as before.

### What isn't led

These are shown on the display's beat with everything else:

- winged aircraft (they bank into their turns, which neither model follows);
- transports;
- an aircraft at rest, taking off, moved in a formation or on a patrol, an attack-move or an attack;
- structures and units without speed;
- units attached to something (loaded in a transport);
- units being built.

A unit at rest looks the same at `D` and at `D + K`, so leading it costs nothing.

Effects are made and ticked when their view arrives, which is about the buffer's depth before that view's beat is displayed.

The effects that follow a led own unit (its hover, exhaust and engine glow, lights, beams from it) read the unit where the screen will draw it when that view's beat is shown: the view's beat plus the lead shown, with the correction the unit is drawn with. Its bones are placed on that transform, not at the server's place `K` beats behind. The predictor takes each view's own units before its effects tick for this. The game log's `hosted effects` line counts these reads (`own units where drawn`).

Projectiles are shown on the display's beat, so a moving own unit is up to `K` beats ahead of where the server fires its shots (at 3 world units per second and a lead of 5 beats, 1.5 units). An own shot new while own units are led therefore takes the lead of the led own unit nearest to where it appeared (within 12 units: the one that fired it) and loses it over `net_ClientPredictShotsMs` (300 ms by default). It leaves the muzzle drawn and is on its real path, and at its real target, from then on. Other players' shots stay as the data has them.

### Switches and counters

| Switch | Default | Does |
|---|---|---|
| `net_ClientPredict` | 1 | 0 shows own units with everything else |
| `net_ClientPredictMaxLead` | 8 | the most beats own units are shown ahead |
| `net_ClientPredictSmoothMs` | 150 | how long a correction takes to fade; 0 applies it at once |
| `net_ClientPredictPoses` | 1 | 0 leaves own units' bodies and animation on the display's beat (only their position leads) |
| `net_ClientPredictWalk` | 1 | 0 leaves led units' legs as the data's bones have them (needs `net_ClientPredictPoses` 1) |
| `net_ClientPredictShotsMs` | 300 | how long an own shot's start at its led unit fades; 0 shows shots where the server has them |
| `net_ClientPredictTrace` | 0 | an own unit's entity id: its prediction is logged every display tick (`PREDLOG`), for diagnosis |

Every 600 views the game log has a line `server driver: own units: ...` with:

- the moves and stops predicted, the lead, and the reaction (beats, and how many orders measured it);
- how many places were shown ahead, past the newest view and held while the game stood;
- the corrections (count, mean and largest length) and how many snapped;
- how many poses were placed with the led units (and of them, with the bones of a view ahead of the display), and how many of those had their walk clip moved (and of those, while the data's bones still stood);
- how many own shots started at a led unit;
- how many routes came from the server, and the guessed routes by result (straight, round something, to the nearest reachable cell, boxed in, cut short) and the time they took.

The server's `views so far` line has the bytes of the path lanes.

### Measured

`tools/server-probe --predict <csv>` runs the same predictor on what a probe player receives, under a display that stands two beats behind the newest view (three on the lossy link) and ticks once a beat, and writes the ordered unit's places. A server played a one-player match against an AI; the probe ordered its commander 8 world units east, then west, every 8 seconds, 18 orders per run, through the probe's own bad network (`--latency-ms` each way, `--jitter-ms`, `--loss`):

| Network | Order to visible motion, without | with prediction | Shown place against the server's at its beat (median, worst) | Largest step a tick, without / with |
|---|---|---|---|---|
| LAN | 687 ms | 186 ms | 0.015, 0.080 units | 0.18 / 0.20 units |
| 50 ms each way, 10 ms jitter | 815 ms | 115 ms | 0.021, 0.167 units | 0.18 / 0.23 units |
| 100 ms each way, 20 ms jitter, 2 % loss | 1045 ms | 146 ms | 0.025, 0.721 units | 0.51 / 0.81 units |

With `--stop-after <seconds>` the probe sends a Stop that long after each order, and it reads which beats had no game time (`--pause-at`, `--pause-every` pause the game). At 100 ms each way with 20 ms jitter, 100 seconds a run (the commander's largest step before a stop: 0.18 units a beat):

| Case | What was measured | Before | Now |
|---|---|---|---|
| 12 stops in a turn (`--stop-after 2.5`) | shown past the place the server rests the unit (median, worst) | 0.143, 0.232 units | 0.005, 0.014 units |
| | drawn back after the stop | 0.198, 0.315 units | 0.005, 0.014 units |
| | largest step a tick (the data's own: 0.29) | 0.438 units | 0.209, 0.235 units |
| | Stop to the last visible motion, the data as it comes / shown (median; worst) | | 1333 / 1131 ms; 1529 / 2037 ms |
| 11 stops on a straight run (`--stop-after 5`) | Stop to the last visible motion, the data as it comes / shown (median) | | 1389 ms / 1097 ms |
| | shown past the server's rest place; largest step a tick | | 0.005, 0.010 units; 0.17, 0.19 units |
| 3 pauses of 4 seconds while walking | drawn back around a pause | 0.360, 0.486 units | 0.000 units |
| | moved while the game stood | 0.283, 0.367 units | 0.000 units |
| 3 orders given in a pause | the game going on to visible motion, the data as it comes / shown (median) | | 213 ms / the first tick |

"Before" for the stops is the first version of the Stop prediction (it carried the data's steps on); for the pauses it is the build before the game-time counting, with the pauses taken from the probe's schedule. The worst stop in a turn came mid-turn, where the predicted arc differed from the server's: the unit rested 0.25 units beside the server's place and was moved there at 0.03 units a tick, never back. A paused server sent one view per beat in every pause measured.

The same runs on a worse link. With 2 % loss added (12 stops, 3 pauses), a stopped unit was shown at most 0.013 units past the server's rest place and drawn back at most 0.063. Its largest step a tick was 0.23 units at the median and 0.62 at worst, where a view came late (the data's own step there: 0.50). In the pauses it neither moved nor went back (0.000 units). With the link cut for 2 seconds inside a pause, and for 6 seconds from inside one pause to just before the next, the unit stood through all seven pauses (0.000 units moved while the game stood).

In a game window (the Windows client as one of two seats, the other a probe that paused the game three times) the client's own summary line counted 423 of 1977 shown places as held while the game stood, with no snap. The window's commander was standing, so this shows the pause mark reaching the predictor in the client itself, not a unit's motion; a Stop pressed in a game window was not run.

Aircraft (three T3 gunships, `uea0305`, moved with the commander by plain moves: `--spawn uea0305:4 --order-group 4 --air 1`, 11 matches of two minutes at 100 ms each way with 20 ms jitter; the probe logs each unit's own share of the lead). While led, a gunship on 60-unit hops was drawn 0.01 to 0.02 units (median) from where the server had it at the beat shown, within 0.39 to 0.45 in nine of ten ticks and 1.09 at worst. Shown on the display's beat it trails its place at the full lead by 4.5 to 5.0 units at cruise.

In the 1.5 seconds after an order given in flight nine of ten drawn places were within 0.07 to 0.16 units, and in the 2 seconds after a Stop within 0.16 to 0.57 (1.18 at worst). With the order carrying a formation but sent as a plain move (`--order-form 1`) nine of ten were within 0.56 to 0.87 (1.64 at worst). Sent as a formation move (`--order-form 2`) the gunships were not led: led by the hover rule there they were 0.41 to 0.52 off at the median, with steps back of 0.87.

Gunships of another faction (`ura0203`, `xra0305`) were within 0.47 to 0.87 in nine of ten ticks and 1.48 at worst. Through pauses (`--pause-at 9.5 --pause-every 8`) nine of ten were within 1.30 to 1.40 and 2.95 at worst.

After a link cut of 6 seconds (`--partition-at 11 --partition-for 6`) the gunships were at most 2.73 off on the first tick back; before their speed was read over the beats between views it was 47. The commander in that match was drawn 31 units off for that one tick and snapped back: the ground model still reads its speed across such a gap. No aircraft's correction snapped in any match.

A led gunship sent back the way it came is drawn turning before the data's unit does; those steps were the server's own at the beat shown (within 0.02 of its step). Steps back that were corrections: 0.4 to 0.6 units on 3 ticks a gunship in the match with pauses, and 0.39 once after the link cut. T2 gunships that can carry a unit (`uea0203`) count as transports and were shown as before.

Stops of a group (three tanks, `uel0201`, or three hover tanks, `ual0201`, spawned beside the commander and moved with it: `--spawn <bp>:4 --order-group 4`) show where the Stop model ends. A unit stopped at a steady pace mid-run rested within 0.08 units of the server's place: the first view of a tank's stop has the same two braking steps, and a hover tank stops within two beats (drawn 0.07 units past).

The sim's other stop, for a unit with another in its way (twice the brake, above), was the case that went wrong: the shown unit braked the usual way, ran past the server's rest place and was moved back at 0.03 units a tick.

Units at a steady pace that the server stopped this way were shown 0.44 units past their rest place in nine of ten stops and 0.78 at worst. They stood more than 0.25 units past it for 3 display ticks on average and up to 11 (17 such stops in three matches). With the first view's step read, they were 0.33 past at worst, and more than 0.25 past for one tick at most (18 such stops in the same three matches; a second set of them: 0.14 at worst of 20).

Units stopped the usual way at a steady pace were shown within 0.02 units in nine of ten stops before and now; one stop in each set went further (0.47 of 11 before, 0.54 of 19 now). What is left is a unit that wasn't at a steady pace when the Stop came: one arriving at its place in the formation, which the server was already slowing in beats the client hadn't seen, or one the server moves aside after the Stop.

Such stops are shown as before: of 89, nine in ten within 0.55 units of the rest place and the worst 0.88 past it (0.55 and 0.93 of 98 before).

Orders towards a target and patrols were measured the same way as the moves above (the commander alone, and a group of three tanks with it). From the click to visible motion an attack took 398 to 544 ms where the data as it comes took 847 to 900 ms (261 to 351 against 638 to 851 in two earlier sets), and a patrol 260 ms against 851. The shown unit was 0.06 to 0.14 units off the server's place at the median in the 1.5 seconds after such an order (0.28 to 0.47 in nine of ten ticks). With the link cut for 6 seconds the lead stayed at 5 beats; before it went to 67 for 7 seconds. The match allows three pauses, so each pause run has three.

Medians of the 17 orders each run could time. "With" is bounded by the display's tick: the first tick after the click already shows the unit setting off. No correction snapped; the largest, 1.04 units, came on the lossy link. The commander moves about 0.16 units a beat (the median step without prediction), so a median error of 0.02 units is an eighth of a beat's motion.

The model and its corrections are tested without the engine in `tests/remote/OwnUnitPredictorTests.cpp` (`scfa_own_unit_predictor_tests`):

- a click moves the unit on its own tick and the server's data takes over without a jump;
- an order applied later and slower than guessed eases onto the server's track;
- a refused order puts the unit back;
- a change of lead doesn't jump;
- a teleport snaps;
- a catch-up tick holds;
- winged aircraft are left alone;
- a gunship:
  - starts from rest as the data shows it and is led once under way;
  - its lead grows without a jump;
  - turned in flight it acts a beat after its order;
  - it brakes into a Stop as the server's does;
  - led into a pause it is held and flies on without a longer step;
  - a lost view doesn't throw it ahead;
  - on a patrol, an attack-move or a formation move, or with `net_ClientPredictAir` off, it isn't drawn by the predictor at all;
- turn rate, stopping at the target and the pairing of answers with commands;
- a Stop:
  - halts the unit where it is drawn;
  - one taken a beat late eases on;
  - a refused one lets the unit go on;
  - a slow-braking unit brakes as the server's does (two steps in the first beat) without a longer step or a way back, also on places rounded as the wire rounds them;
  - a Stop right after a move wins;
  - one given in a pause halts the unit when the game goes on;
  - an order the client doesn't predict ends a Stop (the unit is led again within a second);
  - a move right after a Stop wins;
  - a Stop the server brakes twice as hard is followed from its first view;
- late answers don't set the lead;
- an order queued right after a move waits behind it;
- a unit's multipliers scale its motion and a slowed unit is led at its own pace;
- an order towards a target starts at the click, moves nothing when the target is in reach and is taken back when the server doesn't act on it;
- an order that replaces a move takes the unit off the move's point;
- a patrol's first leg starts at the click and turns with the server;
- an order the client doesn't predict that turns a moving unit off its move's point leaves it running on for its lead only, as a unit with no order does (on the server's place again 1.4 seconds after the turn);
- a pause holds a led unit in place, and an order given in it starts when the game goes on, for a standing unit and for a walking one sent the other way;
- a unit on its route's end stands there.

### Compared with Source's networking

Valve's Source engine is the reference for this design (its SDK's client code and Bernier's "Latency Compensating Methods in Client/Server In-game Protocol Design and Optimization"). The same parts are here. Other units are drawn in the past from a buffer of views, and carried on for at most two beats (0.2 seconds) when a view is late; Source extrapolates for at most 0.25 seconds (`cl_extrapolate_amount`). A player's own units are drawn ahead and worked out again from the newest view every tick, as Source runs a player's unanswered commands again from the last state the server confirmed. An error fades (150 ms here, `net_ClientPredictSmoothMs`; 100 ms in Source, `cl_smoothtime`) and a large one snaps. Nothing is carried on or smoothed through a pause.

Three differences are chosen. The buffer's depth adapts from one beat up, where Source holds two updates (`cl_interp_ratio` 2). At ten views a second a fixed two would put every unit 100 ms further in the past on a good link, and a late view is covered by a made-up beat. The client runs no sim, so only what a model can work out from an order is predicted (ground moves and Stop), where Source runs the game's own movement and weapon code on the client. Attacks, builds and queued orders show the server's motion as it comes. And the server rewinds nothing to judge an order, as Source's lag compensation does for a shot: an order names a unit or a ground point, and the sim does the aiming.
