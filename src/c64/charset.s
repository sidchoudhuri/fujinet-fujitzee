; The Atari client's character set (support/atari/charset.fnt): its ANTIC
; mode 4 characters are the C64's multicolour ones
.export _charset

.rodata
_charset:
.incbin "support/atari/charset.fnt"
