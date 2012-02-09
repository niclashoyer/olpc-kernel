\ OLPC boot script

\ kernel command line
\ macro: CL debug no_console_suspend
macro: CL

\ whether to enable kernel serial driver on CL2 XO-1.75 CN8 UART3 /dev/ttyS2
false value enable-serial

\ -- end of configuration -- \

[ifndef] do-firmware-update
: do-firmware-update  ( img$ -- )

\ Keep .error from printing an input stream position report
\ which makes a buffer@<address> show up in the error message
   ['] noop to show-error

   visible

   tuck flash-buf  swap move   ( len )

   ['] ?image-valid  catch  ?dup  if   ( x error# )
      nip
      visible
      red-letters
      ." Bad firmware image file - "  .error
      ." Continuing with old firmware" cr
      black-letters
      exit
   then

   true to file-loaded?

   d# 12,000 wait-until   \ Wait for EC to notice the battery

   ['] ?enough-power  catch  ?dup  if
      visible
      red-letters
      ." Unsafe to update firmware now - " .error
      ."  Continuing with old firmware" cr
      black-letters
      exit
   then

   " Updating firmware" ?lease-debug-cr

   ec-indexed-io-off?  if
      visible
      ." Restarting to enable SPI FLASH writing."  cr
      d# 3000 ms
      ec-ixio-reboot
      security-failure
   then

   \ Latch alternate? flag for next startup
   alternate?  if  [char] A h# 82 cmos!  then

   reflash      \ Should power-off and reboot
   show-x
   " Reflash returned, unexpectedly" .security-failure
;
[then]

[ifndef] ?ofw-reflash
\ Check for new firmware.
: ?ofw-reflash  ( -- )
   " ${DN}${PN}\bootfw.zip" expand$
   ['] (boot-read) catch  if  2drop exit  then
   img$  firmware-up-to-date?  if  exit  then
   img$ do-firmware-update
;
[then]

: set-command-line  ( -- )
   button-check game-key?  enable-serial or  if
      " ttyS2 " " SP" $set-macro
   then
;

: set-path-name  ( -- )
   button-o game-key?  if  " \boot-alt"  else  " \boot"  then  pn-buf place
;

: set-device-name  ( -- )
   " /chosen" find-package  if                       ( phandle )
      " bootpath" rot  get-package-property  0=  if  ( propval$ )
         get-encoded-string                          ( bootpath$ )
         [char] \ left-parse-string  2nip            ( dn$ )
         dn-buf place                                ( )
      then
   then
;

: set-macros  ( -- )
   set-command-line
   set-path-name
   set-device-name
;

: olpc-fth-boot-me
   set-macros
   ?ofw-reflash
   " ${SP}${CL}"            expand$ to boot-file
   " ${DN}${PN}\vmlinuz"    expand$ to boot-device
   " ${DN}${PN}\initrd.img" expand$ to ramdisk
   boot
;

olpc-fth-boot-me
