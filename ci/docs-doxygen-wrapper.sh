#!/bin/sh
exec /usr/lib64/ld-linux-x86-64.so.2 --library-path /opt/blfx-docs/doxygen-1.9.8/usr/lib/x86_64-linux-gnu --argv0 doxygen /opt/blfx-docs/doxygen-1.9.8/usr/bin/doxygen "$@"
