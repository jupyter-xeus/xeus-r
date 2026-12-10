import os

# Kernel tests compare R's messages, such as parse and evaluation errors,
# with English text. R translates its messages following the developer's
# locale, so run every kernel the tests start with English messages.
# LANGUAGE only selects the language of messages: the locale's character
# encoding, which the UTF-8 tests rely on, is left unchanged.
os.environ["LANGUAGE"] = "en"
