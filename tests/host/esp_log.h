#pragma once

// Host-only stand-in. The error tag is referenced so the host build has no unused-variable warning.
#define ESP_LOGE(tag, ...) ((void)(tag))
#define ESP_LOGW(tag, ...) ((void)(tag))
