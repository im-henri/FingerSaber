#pragma once

// Temporarily compile out the legacy Oculus backend, including its SDK hooks.
// Keep its code behind this single switch so it can be restored later.
#define FINGERSABER_OCULUS_HAND_TRACKING 0
