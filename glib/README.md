# groonga-glib

groonga-glib provides GLib API for Groonga. It supports GObject
Introspection. So you can use Groonga from many languages such as
Ruby and Python via GObject Introspection.

This is experimental.

## Test

Build Groonga with `-DGRN_WITH_GLIB=ON`. It requires GLib and GObject
Introspection. See also `doc/source/install/cmake.md`.

Tests are written in Ruby. They require the `gobject-introspection`
gem and the `test-unit` gem.

```bash
BUILD_DIR=../groonga.build glib/test/run.rb
```
