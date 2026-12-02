#!/bin/sh
#
# clear - erase the display and home the cursor
#
# The ESC bytes are literal: /bin/echo does not expand backslash escapes.
#
echo -n '[2J[H'
