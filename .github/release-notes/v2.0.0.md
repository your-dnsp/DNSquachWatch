DNSquachWatch v2.0.0 — ST7789-80MHz, based on SquachWatch v1.52.0.

Includes Alley Cat, updated camera/glasses clues, a conservative Flock research refresh, sensing refinements, settings scrolling and Terminal font controls. DNSP research submissions, labels, evidence, security, recovery and signed updates remain in place.

**Copy the separate microSD content, then flash using USB without erasing saved settings.** All runtime assets are now under **DNSP Content/v2.0/**, including **packs/**. Copy the whole folder. Older receivers reject this new OTA contract. Missing optional prose uses built-in fallbacks; the companion requires its validated art pack.

The classic 2.8-inch ST7789 CYD is the sole receiver target. Display starts at 80MHz, with a 40MHz option; flash remains 40MHz. Existing partitions and reserved data regions are unchanged.

Automated checks do not replace physical sensing, Wi-Fi handoff, companion timing or microSD soak testing on this build. See the repository's development review for exact validation and upstream dispositions.
