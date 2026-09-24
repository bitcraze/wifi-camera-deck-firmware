## C API

The C API has to define these parts:

GET:
path
type
getFunction

getFunction has to return the correct type

SET:
path
type
setFunction

setFunction has to return error values in a correct way

Open questions:
Can we define multiple ways of defining a path? Simple paths which match directly an internal variable, or more advanced which link to get and set functions (appropiate for mjpeg_quality, which needs to call a function to actually update the quality)
How do we allow a developer to quickly add paramaters to watch or set? -debug service?

Where do we define which schema a namespace implements? - skip schemas for now

It seems to make sense to have a prefix for syslink macros (SL_)

Hypothesis A (crazyflie-like):

SL_CONTROL_NAMESPACE(stream);
SL_CONTROL(u8, mjpeg_quality, current_mjpeg_quality, rw); // exposed as stream.mjpeg_quality. rw means both read and write access

Hypothesis B (at declaration):

SL_CONTROL_RW(stream) static uint8_t current_mjpeg_quality; // exposed as stream.current_mjpeg_quality

Should we implement:
SL_DEBUG static uint8_t current_mjpeg_quality; //exposed as camera.current_mjpeg_quality, where "camera" comes from translation unit

Hypothesis C (function links):
SL_CONTROL()