# Gfx

Gfx is the GPU as a kernel sees it: a thin mirror of wgpu, implemented by a backend plugin, that draws one frame per beat of the render track. It knows nothing of materials, scenes or the ECS. This glossary records its domain language.

## Language

### The device

**Backend**:
A plugin that implements gfx over a real or recorded GPU: wgpunative, or the headless recording adapter.
_Avoid_: Driver, renderer, implementation

**Recording adapter**:
The backend that records every call gfx makes, instead of drawing, for tests to assert on; it draws no pixels, which tests get from the software adapter.
_Avoid_: Mock, fake, null backend

**Device**:
The GPU as every job shares it: creating and releasing resources, writing them, recording and submitting.
_Avoid_: Context, GPU, renderer

**Exclusive device**:
The device as only one job at a time may hold it, for what no other job may overlap: configuring surfaces, recovering a lost device, waiting for the GPU to go idle.
_Avoid_: Device lock, writable device

**Handle**:
A pointer-free name for one GPU resource, which names nothing once the resource is released, and still names it after a recovery.
_Avoid_: ID, reference, resource pointer

**Device loss**:
The device, and every object made on it, stopping working at once: a driver reset, a timeout, a removed GPU.
_Avoid_: Device lost event, crash

**Recovery**:
gfx making a new device after a device loss and recreating every object on it under the same handles; the objects' contents are their owners' to fill again.
_Avoid_: Restore, reset, reinit

### Frames

**Frame**:
What one beat of the render track draws: a framebuffer for each open window, and the encoders recorded into it.
_Avoid_: Frame context, render pass, swapchain image

**Framebuffer**:
The image a window shows next, acquired at the start of a frame and presented at its end.
_Avoid_: Back buffer, swapchain texture, render target

**Surface**:
What a window is drawn through on the GPU; gfx keeps one per open window, named by that window.
_Avoid_: Swapchain, canvas

**Surface request**:
What the application asks every surface to be configured with, its format and present mode; one for the whole application, which a surface honours where it can and falls back from where it cannot.
_Avoid_: Surface settings, swapchain config, window format

**Draw event**:
The event gfx publishes inside each frame, once its framebuffers are acquired, for the application's handlers to record the frame.
_Avoid_: Render event, draw callback

**Standalone encoder**:
An encoder recorded outside any frame, which its owner finishes and submits itself; a frame's encoders are finished and submitted by gfx.
_Avoid_: Free encoder, offscreen encoder

**Readback**:
Copying a buffer or texture off the GPU into CPU memory, by mapping a buffer once the GPU has written it.
_Avoid_: Download, read pixels

**Capture**:
One window's framebuffer in the first frame acquired after it is requested, copied off the GPU and delivered a frame later with the beat it shows.
_Avoid_: Snapshot, screenshot, frame grab

**Submit order**:
The number an encoder is handed under, by which a frame's encoders are submitted, shared by every plugin that records.
_Avoid_: Priority, layer, pass index

### Shaders

**Shader preprocessing**:
Turning a WGSL file with directives (`#include`, `#define`, `#const`, `#if`) into the final WGSL a shader module is created from. It is the backend's work, which gfx exposes through the device.
_Avoid_: Shader compilation, templating
