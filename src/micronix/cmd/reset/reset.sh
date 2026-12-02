#!/bin/sh
#
# reset - restore a full-screen scrolling region and sane terminal modes
#
# ESC[r     reset the scrolling region
# ESC[?6l   origin mode off
# ESC[?7h   autowrap on
# ESC[?25h  cursor visible
# ESC[0m    normal attributes
# ESC[H     home
#
echo -n '[r[?6l[?7h[?25h[0m[H'
