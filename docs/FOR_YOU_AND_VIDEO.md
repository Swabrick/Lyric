# For you, the watch screen and the video queue

## What was wrong

* "For you" was one flat grid of every video, with nothing to tell sections apart.
* A video took over the whole window (no sidebar, no top bar): there was no way to browse while watching, and no list of
  what plays next. Online videos were called "watch" (the last part of their address) in the player and could not appear
  under "continue watching".

## Research: what established apps do (summarised, with sources)

* **Rows with titles, in a stable order.** YouTube Music's home is a set of titled shelves (Listen again, Quick picks, ...)
  and it added chips to filter them; users' complaints about shelves that shuffle or cannot be pinned show that stability and
  control matter as much as relevance (9to5Google on the home feed tweaks, shelf pinning and filters; Android Central on the
  "Listen again" shelf). Netflix puts "continue watching" first and personalises the rows below it (Netflix Help Center,
  "How Netflix's Recommendations System Works"; the UX write-ups on its row design).
* **Carousels need manual control.** The usability literature (Nielsen Norman Group on carousels, Smashing Magazine's
  requirements for carousels, web.dev's carousel guidance, Yale's usability notes) agrees: never auto-advance, show that more
  exists (arrows, a peek of the next card), keep each row short, and give a way to see everything at once. Hence:
  hand-scrolled rows with arrows, no motion by itself, and "Show all".
* **Watching and browsing at the same time.** YouTube's desktop miniplayer (Engadget, TechSpot), theater mode and the
  "Up next" list beside the video (YouTube's 2019 redesign) are the model: a windowed player by default, a larger theater
  layout, true fullscreen only on request, a docked miniplayer when you navigate away, and an Up next panel you can
  reorder.

## What was built

* **For you** (`ForYouView.qml`, `VideoShelf.qml`): topic chips (All plus each shelf's title), then Continue watching (with
  a progress bar and minutes left, local files and online videos), one titled row per feed shelf in the feed's own order
  (each video once), then "More to watch" as a grid. A chip shows that topic as a grid.
* **Watch screen** (`VideoPage.qml`): the video inside the content area (sidebar and top bar stay), title and actions under
  it, **Up next** beside it. Layouts: watch, theater (full width, queue below), fullscreen (only when you press it), and a
  **mini player** docked bottom-right when you leave the page (the video carries on). One persistent video stage owns the
  native surface, so the picture is never re-attached when the layout changes.
* **Up next** (`VideoQueue` in core, `VideoQueuePanel.qml`): what is playing, your queue (play, remove, reorder, clear),
  and suggestions from the feed. "Play next" and "Add to queue" are in the context menu of every video. Autoplay (on by
  default, switch in the panel) continues with the queue, then the open playlist, then a suggestion that was not already
  played. A video that starts by itself does not pull the window back to the watch screen.
* **Online videos remember their title, channel and picture** (`video_meta.json`), so the player, Up next and Continue
  watching show real titles.

## Not done

Dragging to reorder (arrows are used), picture-in-picture outside the application window, a video playlist you can save,
related-video suggestions from YouTube itself (suggestions come from your feed), and a check of the native video surface and
the controls window on Windows with a real mpv (the sandbox draws the layout with a fake video backend).
