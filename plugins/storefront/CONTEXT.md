# Storefront

Storefront is the service a game ships on as a kernel sees it: achievements unlocked, stats set and uploaded, the player's name and language, and an on-screen keyboard, done by a backend beneath it. It knows nothing of windows, input or any one service. This glossary records its domain language.

## Language

**Storefront**:
The service a game ships on, such as Steam, or none. It keeps the player's achievements and stats, knows the player's name and the language they run the game in, and may offer an on-screen keyboard.
_Avoid_: Platform, vendor, store, online service

**Backend**:
What implements storefront over one storefront: storefrontsteam, or the headless backend for a game that ships on none. A game makes it and binds it, and storefront closes it.
_Avoid_: Adapter, driver, implementation

**Headless backend**:
The backend over no storefront, for tests and for a game that ships on none. It accepts every unlock and stat and sends them nowhere.
_Avoid_: Null backend, empty backend, mock

**Achievement**:
Something a player earns once, named as the storefront's own configuration names it. Unlocking one already earned changes nothing.
_Avoid_: Trophy, badge

**Stat**:
A number the storefront keeps for a player under a name, always set to an absolute value and never incremented. The game's own records are the source of truth.
_Avoid_: Counter, score, metric

**Pump**:
The task that gives the backend its turn to run and uploads when an upload is due; the application schedules it from the track it chooses. It is storefront's own, beside platform's pump of the operating system's events.
_Avoid_: Update, poll, tick

**Upload**:
Sending the storefront the unlocks and stats set since the last upload that succeeded. It happens on storefront's own schedule, never at a game's request.
_Avoid_: Store, flush, sync

**On-screen keyboard**:
The keyboard a storefront shows over the game for a player with no physical one. What is typed on it arrives as ordinary input.
_Avoid_: Text input, virtual keyboard, gamepad text input

**Store page**:
The storefront's page for a game, by its id there, where the player wishlists or buys it themselves: no storefront lets a game do either on their behalf.
_Avoid_: Wishlist, shop page
