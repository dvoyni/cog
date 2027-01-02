# cog

A C game engine for standalone games. These are the words its docs, code and tickets use for its parts.

## Plugins

**API**:
A named, versioned set of functions that a plugin offers to the game and to other plugins.
_Avoid_: interface, socket, service

**Plugin**:
Code that implements one or more APIs; each module of cog's is one, and a game may add its own.
_Avoid_: extension, add-on

**Implementation**:
One of the plugins that can stand behind an API, any of which may take its place under the API's one name: `builtin`, `headless`, or a store's such as `steam`.
_Avoid_: backend, driver, variant

**Builtin**:
The implementation of each API that `cog_plugin_register_builtins` registers, but for MCP's, which a game registers itself; a game registers any other in its place. A second call, `cog_plugin_register_builtins_3d`, registers what only a 3D game needs.
_Avoid_: default plugin, core plugin

**Base**:
The part of an API's builtin that reaches no device, which another implementation of that API may build on.
_Avoid_: common, shared, core

**Headless**:
An implementation that does its API's work with no device behind it: no window, GPU, sound card or network, its time and input given to it.
_Avoid_: null, dummy, stub

**Composition**:
The plugins a game registers, in the order it registers them, which is the order they wrap each other in.
_Avoid_: setup, configuration

**API constructor**:
What a plugin gives the registry for each API it implements: given the implementation already there, if any, it returns the one that takes its place, wrapping or replacing it.
_Avoid_: plugin constructor, factory, ctor, binding

**Lifetime**:
What a plugin does as the main loop starts, at each frame, between updates, as the app suspends and resumes, and as the loop ends. It is the plugin's, never an API's: every plugin registered lives its own, whoever implements its APIs by then.
_Avoid_: lifecycle, hooks, update

**Hook**:
A named moment in one plugin's work at which it calls whoever subscribed to it, giving them what they need there. Any plugin may have hooks and any may subscribe, as may the game, while it is composed.
_Avoid_: event, which is the system's or the player's, callback, signal, lifetime

**Carried file**:
A file a plugin or the game needs beside its code, such as a store's library or a licence notice, kept in a folder it registers and shipped beside the executable. Any plugin finds it by name, whoever carries it.
_Avoid_: redistributable, dependency, asset

**Registry**:
Where the APIs, the plugins' lifetimes and the folders of carried files live: an API constructor is given to it under an API's name, and the game and plugins get an API from it by name and version.
_Avoid_: storage, kernel, plugin store

## Files

**Resource set**:
A named group of files' versions for one build, each shipped under its plain name, in the original's place where there is one, when `cogtool` is asked for that set. The game never sees which it was given.
_Avoid_: variant, flavour, asset bundle, profile

**Traits**:
What is said of one file in an optional file beside it, such as that an image holds data and not colour, or how much larger than its pixels it draws. What a file's traits leave out has its default.
_Avoid_: meta, import settings, info, options

**Loader**:
What makes a file's resources when the game first asks for the file, chosen by the file's name. cog registers its own, most with their modules' plugins, those of glTF models, of materials' files and of prefabs' files by a call of their own, and a game may register others or replace cog's. It is no plugin: it has no API.
_Avoid_: importer, plugin, decoder, which reads one format's bytes and may be called by a loader

## Storefront

**Store**:
The service a game is sold on, such as Steam or Google Play, or none.
_Avoid_: platform, vendor, shop

**Storefront**:
cog's API to the store: what a game tells the store it is sold on and asks of it.
_Avoid_: store API, platform services

**Standalone**:
The implementation of storefront for a game on no store: it accepts everything, sends it nowhere, and has no store page. It is storefront's builtin.
_Avoid_: headless storefront, null store, offline

**Achievement**:
Something a player earns once, named as the store's own configuration names it; unlocking one already earned changes nothing.
_Avoid_: trophy, badge

**Stat**:
A number the store keeps for a player under a name, always set and never added to; the game's own records are the truth.
_Avoid_: counter, score, metric

**Upload**:
Sending the store the unlocks and stats it has not had yet, when the store's plugin chooses, never at the game's request.
_Avoid_: sync, flush, store (as a verb)

**Store page**:
The store's page for a game, where the player buys or wishlists it themselves.
_Avoid_: shop page, wishlist

**Overlay**:
What a store draws over the running game: its notices, its web browser and its store pages. A player can turn it off.
_Avoid_: popup, HUD

## Input

**Gamepad family**:
Whose button art a gamepad's player most likely expects: Xbox's, PlayStation's, Switch's or Steam's, or unknown where cog cannot tell. It says nothing of who made the pad, nor of where its buttons are.
_Avoid_: gamepad type, brand, vendor

## Graphics

**Image transform**:
A function that makes a sprite's pixels from its decoded image as it goes into an atlas, choosing the sprite's size.
_Avoid_: converter, filter, processor, import

**Prebaked atlas**:
An atlas whose pixels are one image, packed ahead by the game's own tool, its sprites rectangles of it.
_Avoid_: sprite sheet, static atlas, image atlas, texture atlas

**SDF**:
A signed distance field: a one-channel picture whose every pixel holds how far it is from the edge of a shape, a glyph or an image's art, inside it or outside.
_Avoid_: distance map, outline texture, glow map

**Design size**:
The size a sprite draws at where it is given none, in whole pixels: its image's own pixels times its sprite scale.
_Avoid_: logical size, original size, points

**Sprite scale**:
How many times larger than its image's own pixels a sprite draws, 2 for art shrunk to half, so that a build's smaller images draw as the originals do.
_Avoid_: downscale, density, DPI, @2x

**Design pixel**:
One pixel of a sprite's design size, which its 9-slice borders and its repeats count in.
_Avoid_: point, unit, logical pixel

**Detail**:
How finely a game has everything drawn: at half, each thing counts as half as large on the screen, and so is drawn simpler sooner. One number for the whole game.
_Avoid_: quality, LOD bias, level, which is one of the forms a thing is drawn in

**Level of detail**:
One of the forms an entity is drawn in, the first the fullest and each next one simpler, chosen in each view by how large the entity stands there, for each part of a model by itself. An artist gives them, and then all parts change at one distance, or cog makes them from the first. A level, where no level of a game could be meant.
_Avoid_: LOD, which is for names in code alone, proxy, detail, which is the game's one number, mip, which is a texture's

**Full mesh**:
The first of a thing's levels of detail, which stays its entity's own: what is in view, what a click hits and how large the thing counts go by it at every distance.
_Avoid_: base mesh, LOD0, which is for an artist's names alone, original

**Share**:
How far a thing that fades from one level of detail into the next has come, and so which of its pixels each of the two draws, or which a thing that gets too small to be drawn still has.
_Avoid_: blend factor, alpha, opacity, since neither level is see-through

**Smallest size**:
How many pixels large an entity with a mesh has to stand in a view to be drawn there at all, one number for the game, which an entity may have its own in place of.
_Avoid_: cull size, draw distance, which would be in metres, detail, which scales it

**Card**:
A flat mesh with a picture of a thing on it, which stands for the thing far away. It stands as the artist placed it, or turns to face the camera, about the upright axis or fully.
_Avoid_: billboard, impostor, sprite, which is an entity's own picture

**Material**:
How a surface looks: a shader with the images, vars and features given to it, and how it blends with what is behind. Many entities share one, and what changes in it changes on all of them.
_Avoid_: look, skin, which is a mesh's bond to joints, shader, which is only the code

**Drawing**:
One of the times an entity is drawn in a view, told from its others by a number a plugin gives it. A mesh has one; a terrain has one for each patch.
_Avoid_: instance, which is any entity's place in a draw, copy, which is a prefab's

**Var**:
A value a material gives its shader that is no image, such as a colour or how rough the surface is, known by its name in the shader.
_Avoid_: parameter, property, number, uniform, constant

**Feature**:
Something a shader can do that a material turns on by name, off when left out, so that a material without it pays nothing.
_Avoid_: option, keyword, flag, define

**Variant**:
A shader compiled for one set of what a mesh has, what a material gives and what is turned on.
_Avoid_: permutation, version, specialization

**Shadow map**:
A picture of how far from a light the nearest surfaces are, drawn from the light's place, by which a surface farther away is told to be in shadow.
_Avoid_: depth map, shadow texture, shadow buffer

**Cascade**:
One of the parts a sun's shadow is split into by distance from the camera, each with a shadow map of its own, so that what is near has the finer shadow.
_Avoid_: split, slice, level, which is a thing's level of detail

**Soft edge**:
A shadow's border blurred in place of a hard one, and no wider where what casts is farther off.
_Avoid_: soft shadow, penumbra, both of which widen with the distance from what casts

**Bias**:
How far what is looked up in a shadow map is moved off the surface it lies on, so that no surface darkens itself in stripes.
_Avoid_: offset, epsilon, peter-panning, which is what too much of it gives

**Swept slice**:
All that can darken a cascade's part of the view: what stands in that part, and what stands toward the sun from it.
_Avoid_: shadow frustum, caster volume, the cascade's box, which its map covers and which holds more

**Kept map**:
A shadow map not drawn again in a frame, since nothing it would show has changed since it was drawn.
_Avoid_: cached shadow, static shadow, baked shadow, which never changes

**Camera picture**:
What a camera draws into when it has one of its own, in place of its target: a game chooses how finely its light is kept, how smooth its edges are, how large it is and what it holds beside colour. Post effects bring it to the target.
_Avoid_: frame buffer, intermediate, back buffer, render target, which is any texture drawn into

**Extra output**:
Something a camera picture holds for each pixel beside its colour and its depth, such as the way a surface faces, named by the game and written by shaders that know the name.
_Avoid_: G-buffer, MRT, attachment, channel

**Post effect**:
A material drawn over a whole camera picture to change it, one step or several, such as a glow or tone mapping. A camera has a list of them, its stack, run in order.
_Avoid_: effect alone, which is also a burst of particles or a change to a sound, filter, pass, screen shader

**Tone mapping**:
The post effect that brings light of any strength into what a screen can show, by a curve that keeps what is brighter than white from being cut.
_Avoid_: HDR, which is light kept beyond white before it, colour grading, which changes the look by taste

**Downsample chain**:
A camera picture again at half its size, a quarter and so on, which post effects share.
_Avoid_: mips, pyramid, blur buffer

## Worlds

**Prefab**:
Entities with their components' values, kept outside any world under one root, from which a game puts copies into a world. It comes from code, from a model or from a file of its own, and never changes once made. Its entities name each other alone; another prefab is named whole.
_Avoid_: template, blueprint, archetype, scene, which is cog's object over a world

**Copy**:
The entities put into a world from a prefab, or from a part of it. They are ordinary entities, tied to the prefab no longer; what in them named an entity among those copied names the copy's own.
_Avoid_: instance, which is one entity of an instanced draw, though a prefab is instantiated, clone, spawn

**Part**:
An entity of a prefab other than its root, found by its name, so that a game can ask for its copy, or a file can change it in a prefab copied in.
_Avoid_: child, which is directly below, node, bone

**Described component**:
A component whose fields cog has been told of, so that files, saves and an agent's tools can hold it and a copy's references can be pointed at its own entities. Only the fields declared are kept; the rest take the component's default value.
_Avoid_: reflected, serializable, registered, which every component is

**Derived component**:
A component that one of cog's modules, or another plugin, put on an entity, and not the game, such as the sprite ui gives an element. No save holds it, and an agent's tools show it and leave it alone.
_Avoid_: computed, generated, automatic, inspected, which is said of a field

**Inspected field**:
A field an agent's tools may read and no file or save holds, such as one worked out again each update.
_Avoid_: hidden, transient, debug field

**Kept string**:
A string cog holds one copy of until the game exits, so any number of components may point at it.
_Avoid_: interned, static string, atom

**Spawn time**:
The world's time when a component came onto its entity, from which what plays on the entity counts.
_Avoid_: birth, creation time, start, which is where in that time an animation begins

**Save**:
A world's entities, or some of them with all below them, written as JSON with their described components. Loading one adds them to a world as new entities. The game keeps the text where it likes, most often among data of its own.
_Avoid_: snapshot, dump, saved game, which is the game's whole file

## Terrain

**Terrain**:
A square piece of land: its heights, its holes and which ground is where, kept as a resource, which an entity shows as it would a mesh, simpler with distance. A world may hold many, each independent; a cave is a hole in one, with a mesh in it.
_Avoid_: landscape, which is what several terrains side by side make, heightfield, ground

**Landscape**:
Land of any size, made of terrains standing side by side as neighbours. An author has it whole in a tool, and it is cut into terrains before the game ships.
_Avoid_: world, which is ecs's, map, level, large terrain

**Ground**:
One of the surfaces a terrain is painted with, such as grass or rock, known by its number in a set that many terrains share. A terrain has 8 at most.
_Avoid_: layer, which is visibility's, ground material, splat, texture

**Splat map**:
A picture laid once over a terrain that says how much of each of up to 4 grounds there is at each point.
_Avoid_: paint, weight map, mask, control map, blend map

**Colour picture**:
One picture of a whole terrain from above, optional, that takes its grounds' place far away.
_Avoid_: far picture, base map, albedo map, satellite image

**Patch**:
A square part of a terrain, drawn at one level of detail, larger the further away it is. A game says only how many squares one has.
_Avoid_: chunk, which is ecs's, tile, sector, piece

**Grid step**:
How far apart a terrain's heights stand, in metres: the side of one of its squares.
_Avoid_: step alone, which is the loop's, spacing, resolution, scale

**Hole**:
Squares of a terrain left out, so that what is below shows, such as a cave's mesh.
_Avoid_: cutout, gap, which is a fault between two patches

**Neighbour**:
A terrain standing exactly beside another of its size and grid step, whose heights count in the light along the edge they share.
_Avoid_: tile, adjacent terrain

## Skeletons

**Skeleton**:
The joints a character moves by, their names, how they hang from one another, and how they stand at rest. It may have none, for a character that only changes its shape.
_Avoid_: rig, armature, which is Blender's object

**Joint**:
One of the places in a skeleton at which a body bends or something is held, found by its name. A bone is no entity; a part that moves whole, such as a chest's lid, is one too.
_Avoid_: bone, which is the artist's word, socket, node

**Skin**:
What ties a mesh's vertices to the joints of a skeleton, so that the mesh follows its pose.
_Avoid_: rigging, weights, texture

**Motion**:
How joints move, and how much of each morph target shows, over a length of time: a walk, a smile, a chest's lid opening. It is made for one skeleton and plays on any whose joints have the same names.
_Avoid_: clip, which cuts drawing, animation, which is data a shader reads, action, which is Blender's

**Body part**:
A joint of a character and all below it, on which motions play apart from the rest of its body. Its morph targets are one more, whatever joints they lie at.
_Avoid_: part alone, which is a prefab's, layer, mask

**Mix**:
Motions played together by weights that keep step with one another, as a walk and a run do at the speeds between them.
_Avoid_: blend, which is how colours are drawn over one another, blend tree

**Character**:
An entity with a skeleton, and what stands below it: its body, its hair, what it wears and holds. A chest or a machine that moves by joints is one too. Its own place is the game's, and no motion changes it.
_Avoid_: actor, avatar, model, which is a file

**Joint bind**:
What makes an entity follow a joint of the character it stands below, so that a sword stays in a hand and a lid opens.
_Avoid_: socket, attachment, follower, bind pose, which is a skin's

**Turn**:
A rotation the game itself gives a joint, in place of what plays or over it, as a head that looks at someone.
_Avoid_: override, look-at, aim

**Pose**:
How a character's body stands at one moment, worked out from what it plays and what the game has moved itself.
_Avoid_: frame, which is the loop's, state, stance

**Rest pose**:
How a skeleton stands while nothing plays on it.
_Avoid_: bind pose, which may be another, T-pose, default pose

**Bind pose**:
How a skeleton stood when a mesh was tied to it by its skin, and so how the mesh's own vertices stand.
_Avoid_: rest pose, which may be another, joint bind, which makes an entity follow a joint

**Morph target**:
Another shape of a mesh, held as how far each of its vertices is moved, as a smile of a face or a fatter body. A mesh may show several at once, each by its weight.
_Avoid_: blend shape, shape key, morph alone, shape, variant, which is a shader's

**Moved vertex**:
A vertex of a mesh as its entity's morph targets have it in the frame, before any joint bends it, which the shader draws in the place of the mesh's own.
_Avoid_: morphed vertex, delta, which is what a target holds, skinned vertex, which a joint has bent

**Weight**:
How much of something shows where several are put together: of a morph target, 0 being none of it and 1 all; of a motion in a mix; of a turn over what plays; of a joint over a vertex.
_Avoid_: strength, amount, influence, factor

## Decoders

**Decoder**:
What reads one format of image or sound, told by a file's own bytes and never by its name. A game registers those it needs, cog's or its own; on the web cog's hand the file to the browser. It is no plugin: it has no API.
_Avoid_: codec, loader, importer, reader

## Text

**Icon**:
A picture registered under a name, which a text shows among its letters where its string names it.
_Avoid_: inline picture, inline image, sprite, emoji

**Font run**:
A part of a text whose letters come from another font than the text's own.
_Avoid_: span, language span, font switch

**Marker**:
What a text's string holds to show an icon, to start or end a font run, to keep a space unbroken, or to show a backslash, read only where the text asks for it.
_Avoid_: tag, escape sequence, BBCode

**Markup**:
A string's markers together, which a text asks to have read.
_Avoid_: rich text, formatting

## Localization

**Localization**:
cog's API to a game's strings in the player's language.
_Avoid_: l10n, i18n, translation (for the API), locale, which is the language the player has

**String key**:
The name a game gives one of its strings, the same in every language.
_Avoid_: key alone, which is the keyboard's, message id, source text

**Translation**:
The text of one string key in one language.
_Avoid_: localized string, message, value

**String table**:
Translations loaded together, as a file's are, each under its language and its string key. A game may have several, where a later one adds to those before it and replaces what they share.
_Avoid_: table alone, which is ecs's, dictionary, catalogue, language file

**Chosen language**:
The language a game has told cog to show its strings in, which need not be the one the player's system or store has.
_Avoid_: current language, locale, player's language

**Placeholder**:
The place in a translation where a value goes, by the value's number, as given, as a number the language's way, or as the plural form it chooses.
_Avoid_: marker, which is gfx's, variable, argument

**Plural form**:
One of the wordings a language has for different counts, under the name Unicode gives it: zero, one, two, few, many or other.
_Avoid_: plural alone, case, variant

## Network

**Network**:
cog's API to servers: the HTTPS requests a game makes and the WebSockets it holds open, through each system's own client.
_Avoid_: net, HTTP client, online, sockets

**Request**:
One HTTPS call to a server, sent whole and polled until its answer comes or it fails.
_Avoid_: fetch, download, transfer

**Answer**:
What a server sends back for a request, its status and its body. A 404 is an answer; a request fails only where none came, or not whole.
_Avoid_: response, result, reply

**Linger**:
How long quitting and suspending wait for a request still in flight, in seconds; none unless the game asks.
_Avoid_: grace period, keepalive, flush

**WebSocket**:
A connection to a server held open, over which either side sends whole messages at any time until one of them closes it or it drops. A closed one is never opened again: dialling again opens another.
_Avoid_: socket, channel, session, link

**Drop**:
A WebSocket ending with neither side having closed it, as when the network goes away. One that dies in silence has dropped too, though nothing says so until the game notices the quiet.
_Avoid_: disconnect, timeout, loss

## Loop

**Pause**:
The loop running no updates until it is resumed, while the window, the drawing and the loading go on and the sound is held. The game's to ask for, or an agent's.
_Avoid_: suspend, freeze, stop

**Suspend**:
The system putting the whole app away, as a phone does: neither updates nor drawing run.
_Avoid_: pause, background, sleep

**Step**:
Some updates run while the loop is paused, after which it is paused still. The loop's time moves by exactly those updates.
_Avoid_: tick, advance

**Metric**:
A named number a running game tells about its own work, such as its draws or the time of its update: cog's, a plugin's or the game's own. It has one value for each frame.
_Avoid_: stat, counter, measure

## MCP

**MCP**:
cog's plugin through which agents attach to a running game, there only where the game registers it. It offers no tool of its own and knows none of the plugins that do.
_Avoid_: broker, server, remote control

**Agent**:
A program outside the game that attaches to it while it runs, to look at it and play it: a person's AI assistant, or a script that speaks the same protocol.
_Avoid_: client, bot, user

**Tool**:
Something a running game lets an agent call by name, offered by the plugin whose work it shows or drives, cog's or the game's own. It answers in JSON.
_Avoid_: command, endpoint, capability

**Element name**:
A text the game may give a ui element so that an agent finds it whatever the language. A player never sees it, and several elements may share one.
_Avoid_: id, tag, label

## Languages

**Binding**:
What a game in another language than C imports as cog: cog's headers in that language, under the names they have in C, and what the language needs beside them.
_Avoid_: wrapper, port, SDK
