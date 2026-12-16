# a hera too old is not attached, with a warning

    Code
      attached <- hera_attach()
    Condition
      Warning:
      ! hera 0.6.0.9010 is too old for this kernel, which ignores it.
      i Values are shown as text. Update hera to 0.7.0.9000 or later: `pak::pak("r-jupyter/hera")`.

# the hint says to install hera, or to update it

    Code
      hera_hint(widget)
    Message
      ! hera 0.6.0.9010 is too old for this kernel, which ignores it.
      i Values are shown as text. Update hera to 0.7.0.9000 or later: `pak::pak("r-jupyter/hera")`.

