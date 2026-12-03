#pragma once

// Display strings only. Package family, ABI, wire schemas and repository keys
// keep their original identifiers so an update can reuse existing installs.
#ifdef GH_NEXIA_CONSOLE_THEME
#define GH_PRODUCT_NAME "Nexia PC"
#define GH_PRODUCT_HEADING L"NEXIA PC"
#define GH_PRODUCT_DEVICE "Nexia PC on Xbox"
#else
#define GH_PRODUCT_NAME "Greenhouse"
#define GH_PRODUCT_HEADING L"GREENHOUSE"
#define GH_PRODUCT_DEVICE "Greenhouse Xbox"
#endif
#define GH_PRODUCT_WIDEN_LITERAL_(s) L##s
#define GH_PRODUCT_WIDEN_(s) GH_PRODUCT_WIDEN_LITERAL_(s)
#define GH_PRODUCT_NAME_W GH_PRODUCT_WIDEN_(GH_PRODUCT_NAME)
