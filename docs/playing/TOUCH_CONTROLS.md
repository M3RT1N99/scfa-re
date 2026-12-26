# Touch controls

On a phone the game is played with the fingers. On Android the game takes a touch screen's fingers itself, because its window layer turns off SDL's mouse of the first finger. There the touch layer (`src/moho/ui/TouchLayer.cpp`) plays them by one of two schemes, or leaves them to SDL. One scheme, Griff, has a second setting for what is new in it. Options → Gameplay → **Touch controls**, the first entry there, chooses. The entry shows only where the game takes the fingers (`Touch_Screen`). A change holds at once, and Griff's buttons come with the next game:

| Setting | The fingers in a game |
|---|---|
| Griff (default) | The touch scheme [Griff](#griff): a drag from the handle beside the selection gives it a route, a tap selects or orders, and the rail at the top left has Box and Plus |
| Griff Enhanced | Griff with what is still being tried out in it ([Griff Enhanced](#griff-enhanced)) |
| A finger as the mouse | [Fingers as a mouse](#fingers-as-a-mouse): a tap clicks, a held finger is the right button, two fingers move the camera |
| Off | SDL's mouse of the first finger, as on a desktop: the left button alone |

Outside a game the fingers are the [menus'](#menus) with either scheme. Every size below is in millimetres of the glass: the layer measures the screen from what the system says of it (`src/platform/touch/ScreenSize.h`, from the display modes and densities `GameActivity.screenNumbers` reports), and where the system can't say, it can't measure and the fingers stay SDL's mouse. A finger that starts to do something else (a hold, a rest, a group stored) gives a short buzz where the device can.

## Fingers as a mouse

The mouse the game was made for, on the glass (`src/platform/touch/TouchInput.h`). What a gesture is shows only after it began, so until then only the cursor's place goes to the game.

| Gesture | Mouse |
|---|---|
| A tap | A click of the left button; two within 400 ms and near each other are the game's double click |
| A finger that moves | A drag with the left button: a selection box, a slider |
| A finger that stays 350 ms | The right button, pressed until the finger lifts: an order, which the game gives when the button goes up; moving before that turns a formation |
| A quick tap of two fingers | A click of the right button where the second came down |
| Two fingers that move together | A drag with the middle button, which moves the camera |
| Two fingers that move apart or closer | The wheel between them, which zooms |

While a building's ghost waits to be placed, a finger would cover the place it chooses, so one finger moves the ghost and only a tap places it:

- a tap on the game's UI is the UI's, such as another building's button;
- a tap away from the ghost puts the ghost there;
- a tap near the ghost places the building where the ghost is; with Shift the ghost stays for the next;
- a finger that moves takes the ghost along, from wherever on the screen it landed;
- a finger that stays away from the ghost takes it along by the smallest steps, for setting it against another building, and places nothing when it lifts;
- a finger that stays on the ghost and then moves draws a line of buildings from there with the game's own preview, which go up when it lifts; a second finger gives the line up;
- a quick tap of two fingers is the right button, which cancels.

Fingers beyond the two a gesture uses are ignored. A mouse's pointer goes on being somewhere and the game shows what it is over; a finger's leaves 300 ms after the last finger lifted, so that a rollover does not stay in the way of what it opened.

A finger held on a control to read its tip can lift and go on reading (`src/platform/touch/HeldTip.h`). A tooltip or a launcher's tip that had shown for 300 ms when the finger lifted stays with the pointer. It stays until the next finger comes, which then does what it does, or until the tip goes by itself. A tap's tip goes with the pointer, so a tap on a button leaves none.

A finger that rested while a tip showed only read it: the right click a rest is does nothing there, as most controls would take it as a tap (Stop would stop the units).

Controls whose right click does something of its own keep it, as a finger has no other way to it (`touchtips.lua`):

- the automatic modes of overcharge, missile building, diving, drones and carriers;
- the attack order's target priorities;
- assist, dock, transport and the shield toggle;
- the construction panel's units: a build icon or a stack in a factory's queue takes one out of it, a stack of selected units leaves the selection, a template opens its options;
- FAF's avatars, the team colours, the Mods Manager's favourites and the lobby's empty slots.

So does any control FAF's lists there don't name, such as a mod's, whose handler of a click (`HandleEvent`, `OnClick`) reads the right button itself, as `event.Modifiers.Right`; one that leaves the click to another function is only read. A tooltip counts from when the options' tooltip delay is over and it is drawn. The quick tap of two fingers is the right button whatever tip shows.

## Menus

Outside a game the fingers read and scroll screens (`src/platform/touch/PageInput.h`). So they do in a game whose UI says so (`Touch_SetFingers`): the battle that plays behind the launcher's menus says so, and every other game's UI says the fingers are the game's. Over an open dialog or window of such a game, the minimap excepted, they are the menus' too (`Touch_SetMenuBoxes`).

- A tap is a click, also after a rest, as a careful finger is slow.
- A finger that rests 500 ms (it buzzes a second time) and lifts without moving is a click of the right button.
- A finger that moves mainly up or down scrolls the list under it and presses nothing. The launcher's lists, the lobby's chat and the remastered windows follow the finger by the pixel and glide on when it lifts while it moves (`ScrollTouch` in `data/scfa/modules/lua/ui/launcher/widgets.lua`); the next finger on a gliding list stops it, and a tap that does so clicks nothing. FAF's own lists follow it one to one by whole lines (`src/platform/touch/ListDrag.h`). One that only the wheel scrolls gets one notch for every 5 mm of the finger's way, at the place the finger came down.
- A finger that moves mainly sideways is a mouse's drag from where it came down: a slider.
- A finger that rested 300 ms and then moves is a mouse's drag in any direction: a scroll bar's thumb, a window.
- Two fingers do nothing.
- The phone's Back is Esc: it closes the newest open dialog or list, and asks whether to leave when none is open. While the keyboard is up, the first Back only hides that.

### A phone's window

A phone's screen is about a fifth as high as a desktop's, so the launcher, the lobby's room and the match's menu have a second layout for a low window (`Low` in `data/scfa/modules/lua/ui/launcher/theme.lua`), which a small window on a desktop gets too. A window counts as low below 600 units of height; one unit is one pixel at 100 % menu scale, and a phone has 410 to 580 of them, by its shape.

- **The scale** comes from the system's own display scale at the first start, and the largest step that leaves the match's panels their room is used (`data/scfa/modules/lua/ui/uiscale.lua`). A touch screen has steps up to 400 % for that. So everything is as large on the glass of a sharp screen as on that of a coarse one. The match's panels are at two thirds of the menus' scale on a touch screen: at the whole of it they left the map a strip in the middle, and at two thirds a build button is still 6 mm.
- **The lines belong to the lists.** The top bar is narrower and names the page, the page's own tabs stand beside the strip of pages, the headings and captions are gone, and details stand beside a list from the top.
- **FAF's own dialogs** with one layout for every window (save, load, the replays' list, Notify, the score screen) are laid out at the scale that fits the window, when it is too small for the chosen one (`Fitted` and `BeginScore` in `uiscale.lua`).
- **A campaign's speaker** stands beside the multifunction panel at half its size with the words at its right (the `missiontext.lua` hook), in a low window and on any touch screen. FAF puts the words below the picture. There they were under a low window's edge, and the picture covered the touch scheme's buttons, which a touch screen has whatever its window's height.
- **With a touch screen**, whatever the window, a list's and a dropdown's rows are 36 units high instead of 28, a checkbox's mark is larger, a tap on an option shows its help, and the texts say tap instead of click (`Touch` in `theme.lua`).
- **A key binding is set with taps**, as a touch screen has no keyboard: Change key (Options > Key bindings) shows the digits, the letters, Tab, Space and F1 to F12 to tap, with Ctrl, Alt and Shift to light for a combination (`keyspage.lua`).

## Tap help

A finger is wider than FAF's small controls, so a tap beside one still hits it (`src/platform/touch/TapTarget.h`, `UI_TapTarget` in `src/moho/ui/CUIWorldViewEvents.cpp`). A tap on a control that is not small clicks where it landed. Any other tap goes to the nearest small control within 2.5 mm of it. A small control is one less than 5 mm across that a press can act on (a handler of its own, not a plain text or picture). The control the tap is on comes ahead of those only near it. The press lands on that control's pixel nearest to the finger, as sliders and scroll bars act on the place of a press. It holds for the taps on FAF's UI in the menus and with both schemes; on the minimap, or with an order armed, which wants that very place, a tap clicks where it landed.

## Griff

Griff is a scheme made for fingers, in FAF's own UI and look, which needs no right button and no keys. A handle beside the selection gives it routes; a tap acts by what it lands on; a rail of two buttons at the top left, Box and Plus, changes the next action; buildings are planned on the map before anything is ordered. FAF's UI draws all of it (`data/scfa/modules/lua/ui/griff/`), and the engine decides what each gesture clicks (`src/moho/ui/Griff.cpp`), with FAF's own inputs: what Griff orders, a mouse and keyboard could order too.

A finger may wander 2.5 mm and still stay. One finger:

- **moves** the camera, from where it passed those 2.5 mm, and the camera glides on when the finger lifted moving; with Box lit or held it draws a selection box at once; on a panel or the minimap it drags as a mouse;
- **taps**, which the game decides by what is under it ([Taps and the ladder](#taps-and-the-ladder));
- **rests** 300 ms, which a ring shows. On a waypoint of the selection's orders the rest marks it, and lifting deletes that order (moving gives the mark up). On the ground with a selection the rest is the right button's: moving turns FAF's formation to face the drag, and lifting orders it. Anywhere else moving is the left button's drag from there, as a mouse's: a selection box on the map, an armed order's own drag (an area order), the minimap's camera, a panel's drag. On a panel, lifting is FAF's right click there;
- **starts on the handle**, which draws a route ([The handle and routes](#the-handle-and-routes)).

Two fingers zoom at their middle and move the camera with it, and the one left of them moves it on; a second finger on a pan makes two of it. A quick tap of two fingers lets the selection go. The cross above the construction panel is Griff's Esc: it drops the draft, disarms an armed order, or lets the selection go.

FAF can split the screen into two map views, each with a camera of its own; a finger moves the camera of the view it is on, as a mouse's middle button and wheel move the one under the pointer (`src/moho/ui/GriffCamera.h`).

### The handle and routes

The handle stands beside the selection, framed as the game frames a selected unit and with the selection's count in it, where it covers none of the selection's units. Where the group is out of view or under a panel, the handle waits on the free map towards the view's middle with FAF's ping arrow pointing at the group (`src/moho/ui/GriffPlace.h`).

- A tap on the handle takes the camera to the selection.
- A drag from the handle draws a route, which FAF's command graph shows as the order will look: a waypoint about every 15 mm and at each corner, at most 32, which stand further apart along a longer route. Lifting orders it. The selection's orders are replaced (Plus queues the route's after them). The route's end is FAF's right click where the finger lifted, so a route that ends on an enemy attacks it, one that ends on one's own unit guards or assists it, and one that ends on a wreck reclaims it. A label above the finger, in FAF's tooltip, says what lifting gives. With FAF's attack-move armed (its orders panel's button) the route's waypoints are attack-moves. A route that ends on the minimap goes where it ends there; one that ends on a panel is given up.
- A route that ends within 8 mm of where it began is a loop: longer than 40 mm a patrol, where FAF offers a patrol for the selection; shorter, it is given up. A second finger also gives the route up.
- A rest on the handle (300 ms) arms FAF's Distribute orders (its key G), where the game says the selection can: lifting spreads the selection's orders among its units. Moving on draws the route as ever.

A lift counts where the finger was 50 ms before it, as fingers wobble as they lift.

### Taps and the ladder

A tap on one's own unit selects it; with Box it adds the unit to the selection or takes it out. A tap anywhere else gives the selection FAF's right click there: a move, an attack, a reclaim, by what lies there; with Plus the order is queued. A tap picks one's own unit up to 3.5 mm beside it, 2 mm with troops selected, so that a tap for a move beside them does not take the selection from them.

Taps soon after each other climb a ladder: a tap within 350 ms of the last one's lift and 6 mm of it climbs a rung, by what the ladder's first tap was (`TapLadder` in `src/platform/touch/TouchInput.h`).

| The first tap | The second | The third |
|---|---|---|
| Selected one's own unit | All of its type on the screen | All of its type on the map |
| Moved the selection | An attack-move there instead | Nothing more |
| Was on nothing, with nothing selected | All of one's own mobile units on the screen | Nothing more |
| Was on a group's icon ([The groups](#the-groups)) | The group again, and the camera to it | Nothing more |

On FAF's UI the second tap is the game's double click there, within the game's own time and reach. Plus and Box keep a tap off the ladder, as does any other gesture between.

### The rail

Box and Plus (`src/platform/touch/Rail.h`), at the top left in the look of FAF's order buttons, with Groups, which shows and hides [the groups](#the-groups)' icons, and in a replay Time, which opens the replay's timeline bar and puts it away. Nothing else opens the bar while Griff plays: at the screen's bottom, where it comes up for the mouse, a finger only moves the map.

- **Box** makes the next drag on the map a selection box, and a tap on one's own unit adds it to the selection or takes it out. In the draft, with an extractor picked, its drag is a box over deposits. With [Griff Enhanced](#griff-enhanced) the drag can be a lasso too (`src/moho/ui/GriffLasso.h`). A finger that goes around units and comes back towards where it began selects what its line goes around, by the middle of each unit. FAF's box gives way to the line as soon as it counts.
- **Plus** is Shift: the next order is queued after the selection's orders, and a rest on a group's slot adds to the group.

A tap lights a button for the next action, which puts it out, as does a second tap. Held, a button counts until it goes up and 150 ms after, as a thumb and a finger often lift together; a thumb may hold Plus while another finger taps. An action that has no use for a button leaves it lit: a pan, the handle's tap, and in the draft its plans, so that a lit Plus waits for the tick. A finger on a button lights FAF's glow over it at its brightest at once. The glow pulses while the finger stays, as FAF's does under the mouse, and fades within a third of a second after the lift. Groups, Keys, its actions and Time light so at each tap, so that a tap shows too. FAF's orders panel has the attack-move, also for factories alone, whose rally point it sets (the `orders.lua` hook), so the rail has no Attack.

Under these stand **Keys** and the key actions the player put beside it (`griffkeys.lua`), as a touch screen has no keyboard. Keys opens a panel of FAF's key actions, with FAF's words for each; it leaves out what FAF's panels have a button for or Griff a gesture, what acts where the mouse is, and what FAF's developers have keys for. A tap runs one, as its key does. A rest puts it beside Keys as a button of its own or takes it out. There are at most seven such buttons, and the profile keeps them. Distribute orders (the key G, "Spread attack" here) is there from the start, and spreads the orders of the selected unit that has the most.

With [Griff Enhanced](#griff-enhanced) the panel has a column more, of FAF's key actions that act where the mouse is: copy a unit's orders, upgrade a building, cap one, target a unit's kind first, split the selection by a line. A tap on one lights its button, or Keys, and a hint says what to tap; the next tap on the map does it there. Meanwhile fingers move the camera. Only that tap runs it: a second tap on the button, the cross, two fingers' tap, a mouse's click of either button and a change of the selection put it away, and a rest does nothing, as with an order armed. A draft with plans comes first.

### The draft

With Griff a build icon of FAF's construction panel opens Griff's draft instead of FAF's ghost (`src/moho/ui/GriffDraft.h`): buildings are planned on the map first, and nothing is ordered until the tick.

- A tap places a plan where it came down, or removes the plan it is on. A plan stands only where FAF's own build check lets the building stand; an extractor takes the free deposit within 5 mm of the finger.
- A drag from the newest plan draws a line of them, in one of eight directions; a drag from another plan moves the whole draft; with Box and an extractor picked, a box over deposits plans one on each free deposit in it. Any other drag pans, and a second finger gives the line, the move or the box up.
- A finger that rests 400 ms on the map, on no plan, shows the plan its lift will place under it.
- The tick orders the plans, for the builders that were selected: each as FAF's build mode orders a click at its place, whether the map shows that place or not, so the camera stays where it is. Their queues are replaced, or with Plus the plans are queued after them.
- The tick with Plus's + stands above the tick. A tap queues the plans after what the builders do, as the tick with Plus does, so that a building under way is not left. Builders without orders build them at once, as with the tick, so it stays when they finish theirs. Builders that assist finish helping with what is being built and then leave for the plans. It does not show while each builder's orders hold one that never ends, a patrol or a drone pod's assist of its commander, as a plan behind it would never be built.
- The cross, or a quick tap of two fingers, drops the draft.

A draft holds 30 plans at most. Another build icon takes its building for the next plans. Plans show as the ghosts of FAF's build preview. The map draws the ground each building takes as FAF's build mode does (`src/moho/ui/GriffSkirts.h`): of each plan, of the line a finger draws, and of each structure in view, brighter beside a plan that gains adjacency from it. Each plan, and each building of the line a finger draws, shows the rings FAF's build mode draws around the building under the cursor (`RangeRenderer.cpp` `RenderDraftRings`). The rings are how far its weapons and countermeasures reach, what its radar, sonar, omni or counter-intelligence covers, and its build range. They do not show when *Build Preview* is off in FAF's map options. An order armed while the draft has plans is refused with a hint: tick or drop them first.

### The undo

For 5 s after a gesture that gave an order, an Undo button stands on the rail, and a tap takes the gesture's orders back (`src/platform/touch/Undo.h`, `src/moho/ui/GriffUndo.h`): units that had nothing to do before it stop, the others go on with what they had. It is offered after the draft's tick too, and for two things of Griff's own that order nothing. A draft of two plans or more that the cross or two fingers dropped comes back. A group that a rest stored over other units gets them back.

The undo uses FAF's own inputs: each of the gesture's orders is taken out of its units' queues as FAF's Shift+Ctrl right click on its waypoint takes it, and a queue the gesture replaced is given again order by order, queued. Where FAF can't give an order again or take it out, a hint says the undo went only in part. There is one level: a new gesture's undo replaces the last, and any other order ends it.

### The groups

Supreme Commander 2's groups, as on a console (`src/moho/ui/GriffGroups.h`): the units one gesture ordered together, and the units a factory makes of one order, are a group. While the game draws strategic icons, one round icon in FAF's strategic icon art stands at the group's middle with its count, and a tap on it selects the group; a second tap (the ladder) selects it again and takes the camera to it. A unit stays in the group of the gesture that ordered it last; a group of fewer than two units shows no icon.

Griff has no Ctrl to make a control group with, so groups 1, 2 and 3 always show in FAF's own column of control groups, an empty one dimmed (the `controlgroups.lua` hook). A tap on a slot is FAF's click on it, two its double click; a rest stores the selection there, as Ctrl and the number do, and with Plus adds the selection to the group. FAF's other groups stay FAF's.

### Griff Enhanced

A setting of its own beside Griff, for ideas that need a while in real games before they are Griff's: everything above, and

- **a route from a group's circle**: a finger that starts on a group's round icon and moves draws a route for the units of that group, whatever was selected before, and one that rests there is the handle's rest for them. A quick tap selects the group as in Griff. Where the selection is one such group, its circle takes the handle's place and the handle does not show. The handle comes back where there is no circle to start on: zoomed in, with the group out of view or beside a panel, and for any other selection. With Box lit a drag from a circle is a selection box;
- **the plan above the finger**: a finger that rests in the draft shows its plan 12 mm above the fingertip instead of under it, and the lift places it there, so that the place is seen as it is chosen. A tap still places a plan where it came down;
- **a waypoint's drag**: a finger that rests on a waypoint and then moves takes the waypoint along, as FAF's own Shift drag of it does. The order goes where the finger lifts: a move to that place, a building's order to that ground, an attack to the unit of the same army nearest to it. A second finger puts it back, and so does the Undo button after the lift, while the order still waits, unless the unit it was on has died or a mouse has dragged it on since. Lifting without moving deletes the order as in Griff;
- **the map goes on at the edge**: a finger that draws a selection box, a route or a line of the draft's plans, or takes a waypoint or the draft along, and stays within 6 mm of the view's edge for 200 ms moves the map there, as a mouse on the window's edge does in FAF. The nearer the finger is to the edge, the faster the map moves. FAF's option *Screen Edge Pans Main View* turns it off here too. What was drawn stays with the map, so a box may hold more than the screen shows, and a route may begin beyond it. Once the map has moved under a route, its waypoints before the end are orders for the ground where they were drawn (`UI_OrderAt` in `src/moho/ui/TouchWorldView.h`). Its end is a click on what is under the finger, as ever. A route's scroll ends where the camera would lose sight of its start, and there is none over the minimap, where a route may end. A drag that begins at an edge moves nothing there before the finger has been away from it (`src/moho/ui/GriffEdge.h`);
- **a pull towards targets**: a tap, or a route's end, up to 3.5 mm beside an enemy's unit or a wreck is on it, where nothing is nearer. It pulls towards an enemy where FAF offers the selection an attack, and towards a wreck where it offers a reclaim. An armed attack or reclaim pulls towards its own targets alone. A rest's formation, a route's waypoints before its end and factories alone have no pull. FAF's cursor picks the target (`UI_SetCursorPull` in `src/moho/ui/CUIWorldViewEvents.cpp`), so a route's label says the attack or the reclaim before the lift;
- **two fingers' double tap**: a second quick tap of two fingers within 350 ms of the first is FAF's zoom-pop, its key action of that name. Near the ground the camera goes out to the whole map. From high up it comes down between the fingers, as near as *Zoom Pop Distance* in FAF's options says. The selection that the first tap let go is back. In the draft two fingers' tap drops the draft as in Griff, and a second one is a first;
- **a tap in a crowd**: where units of several kinds stand under the fingertip, a tap takes the nearest. A further tap there, later than the ladder's 350 ms, takes the nearest of a kind that had no turn yet, up to 3.5 mm beside the finger. So the commander comes out from among its engineers without a zoom. After the last kind it begins again. A double tap still takes all of the type that was selected as it began. The handle stands clear of the place of such a tap. With one kind alone, or with Box or Plus, a tap does what it does in Griff (`src/moho/ui/GriffCrowd.h`).

### What Griff shows

Everything Griff shows is FAF's UI, in FAF's look and at the HUD's scale; only its buttons have a frame of their own, a key drawn sharp enough for the screens of phones and tablets (`data/scfa/textures/ui/griff-key.dds`):

- the rail, the Undo button, Keys and its actions, and the draft's tick, its cross and the tick with Plus's + above the construction panel, made as FAF's orders panel makes its buttons (`griffhud.lua`); its hints where FAF prints its own messages;
- the panel of key actions, in FAF's popup (`griffkeys.lua`);
- the handle, a resting finger's ring, a route being drawn as FAF's command graph draws an ordered one with its label in FAF's tooltip, the draft's plans and Box's box over deposits (`griffmap.lua`);
- the groups' icons (`griffgroups.lua`).

The touch layer keeps the fingers on Griff's buttons: a finger there is the button's, never the game's (`src/platform/touch/Covers.h`), and the handle keeps clear of them. Griff's buttons step aside from whatever the player opened of FAF's: its windows, its popups, the dropouts of its multifunction panel, the content of its tabs, and the launcher's dialogs (`src/platform/touch/Opened.h`, `opened.lua`). A window may stay open the whole game, as the minimap does. So the rail with its rows of keys moves under a window that lies on its place, or right of it where there is no room under it (`Stand` in `griffhud.lua`). There it keeps clear of a mission's speaker and of the unit view. The chat's window closes by itself, so the rail steps aside from it instead. They hide with FAF's UI.

### Past the map's edges

On a phone's small screen FAF's panels along the view's edges hid the map's edges where the engine holds the camera. With Griff the main view's camera may go past the map's edges as far as each edge needs to come out from under the panels; Griff measures what the panels cover, and the camera's clamp (`CameraImpl::ClampTargetPos`) lets the camera go that far (`src/moho/ui/GriffCameraClear.h`).

## Lua

| Function | What it does |
|---|---|
| `Touch_Screen()` | Whether the game takes a touch screen's fingers itself, so that the schemes apply |
| `Touch_SetScheme(scheme)` | `'griff'`, `'griff_enhanced'`, `'mouse'` or `'off'`, from now on: the options' Touch controls |
| `Touch_SetFingers(menu)` | Whether this game's fingers act as in the menus; `gamemain.lua` says it for each game's UI, `score.lua` for the score screen; after a game's end the fingers stay the game's until then |
| `Touch_SetHud(factor)` | The session's UI factor, by which Griff sizes its handle |

The `Griff_*` functions are the calls between FAF's UI and the engine (`src/moho/ui/Griff.cpp`, `GriffShown.cpp`):

- what the UI reports: the selection on the screen, what the player opened, where it drew Griff's buttons, the orders FAF gave;
- what it asks: what Griff shows, the draft's plans, the groups' icons;
- its answers to the engine's questions.

Each one's help text is in the engine.

## How it is built

| Part | Where |
|---|---|
| The rules: gestures, the rail, routes, the undo's button, the draft's plans, the covers, the screen's size | `src/platform/touch/`, with no engine type in them, tested by `scfa_touch_tests` (`tests/touch/`) |
| The touch host: SDL's fingers, on the window system's side | `src/platform/sdl/TouchSdl.cpp`; `WindowSdl.cpp` hands it the fingers where SDL makes no mouse of them |
| The touch layer: the scheme, the millimetre, the rules' answers as the game's mouse | `src/moho/ui/TouchLayer.cpp`, `TouchMouse.cpp`, `TouchMenus.cpp` (the menus' lists); `WinApp.cpp` installs it |
| Griff in the game: the handle's place, taps, routes, the draft, the groups, the undo, the camera | `src/moho/ui/Griff.cpp` and its rules in `src/moho/ui/Griff*.h`, tested in `tests/touch/` |
| FAF's UI | `data/scfa/modules/lua/ui/griff/` and the hooks of FAF's files under `data/scfa/lua/` (`gamemain`, `construction`, `controlgroups`, `missiontext`, `multifunction`, `orders`, `tabs`, `popup`, `window`, `options`) |
| The engine's own parts | `CUIWorldViewEvents.cpp` (a finger's taps on the ghost, the tap help), `CUIWorldView.cpp` (the draft's ground), `CameraImpl.cpp` (past the map's edges) |
| Android | `GameActivity.java` (the screen's numbers, the buzz), `GameSurface.java` (a move's fingers all arrived, a palm the system took back) |
