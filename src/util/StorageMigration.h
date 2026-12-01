#pragma once

// Run after mounting the card, before any consumer opens the private stores.
bool migrateLegacyStorage();
