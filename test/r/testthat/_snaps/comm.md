# a closed comm can't be opened or sent to, and closes once

    Code
      comm$send()
    Condition
      Error in `comm$send()`:
      ! Can't send a message on comm "abc": it is closed.

