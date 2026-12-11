# Trajectory

Shows where your icon will go **if you click** (green) and **if you don't** (red).

**Early click fix:** a click that would kill you is delayed by a few physics steps if that saves you.

**Late click fix:** a click that came a bit too late rewinds a few physics steps, as if you clicked in time.

Predictions only see walls, spikes and slopes (not orbs, portals or moving triggers), so busy levels can confuse it.

Made with Claude. Trajectory code based on Eclipse Menu (EPL-2.0).
