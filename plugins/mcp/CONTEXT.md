# MCP

MCP is a running game as an agent sees it: what the game's plugins offer an agent to look at and do, served over the Model Context Protocol by one plugin that knows nothing of what any of it does. This glossary records its domain language.

## Language

**Agent**:
An external, LLM-driven client attached to a running game. It observes through capabilities and reaches the game only through synthetic input.
_Avoid_: Client, user, bot

**Capability**:
A named, described, typed unit of what a plugin offers an agent, with its own request and response types. Each is bound on its own, and the set is fixed from the kernel's start to its end.
_Avoid_: Tool, action, endpoint

**Provider**:
A plugin that binds capabilities, one of cog's or the game's own. It speaks cog's types only, never the protocol's, and works the same whether or not the broker is listed.
_Avoid_: Adapter, source

**Broker**:
The mcp plugin: it collects every capability bound in its kernel and serves them to an agent. It holds no knowledge of what any capability does.
_Avoid_: Server, gateway, bridge

**Tool**:
The protocol's rendering of one capability: its name, schema, description and annotations as an agent's client sees them. Written by the broker, never by a provider.
_Avoid_: Use Capability when talking about cog

**Burst**:
One capture request that writes a still every so many render beats, a number of times. It is not a recording: nothing is encoded or played, and an agent reads a few of the stills rather than all of them.
_Avoid_: Sequence, film, recording, video

**Still**:
One picture a capture request wrote, with the beat it was taken from, naming the moment it shows.
_Avoid_: Screenshot, frame grab

**Synthetic input**:
Input an agent sends, folded in with the player's as any source's is and carrying no mark that tells it apart. A key or button the agent presses stays held until the agent releases it, whatever has the focus.
_Avoid_: Simulated input, fake input, injection
