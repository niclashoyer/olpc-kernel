\ OLPC boot script
visible
dev /cpus
new-device
   " cpu" device-name
   " cpu" device-type
   1 " reg" integer-property
   : open true ;
   : close ;
finish-device
dend

\ Moltres clock control register access.
: cc2@  ( -- n )  150 pmua@  ;  \ PMUA_CC2_PJ
: cc2!  ( n -- )  150 pmua!  ;  \ PMUA_CC2_PJ

\ Reset the second high performance core.
: mpcore2-reset
   [char] R emit space  \ progress report
   cc2@ dup h# 0200.0000 invert and cc2!  \ reset
   d# 1 ms
   h# 0200.0000 or cc2!  \ release
;

\ Reset handler.
code spin
   mrs r0, cpsr
   bic r0, r0, #0x1f
   orr r0, r0, #0xd3
   msr cpsr,r0

   mov r0, #0                      \ set up for MCR
   mcr p15, 0, r0, cr8, cr7, 0       \ invalidate TLBs
   mcr p15, 0, r0, cr7, cr5, 0       \ invalidate icache
   mcr p15, 0, r0, cr7, cr5, 6       \ invalidate BP array
   mcr     p15, 0, r0, cr7, cr10, 4  \ DSB
   mcr     p15, 0, r0, cr7, cr5, 4   \ ISB

   mrc p15, 0, r0, cr1, cr0, 0
   bic r0, r0, #0x00002000          \ clear bits 13 (--V-)
   bic r0, r0, #0x00000007          \ clear bits 2:0 (-CAM)
   orr r0, r0, #0x00000002          \ set bit 1 (--A-) Align
   orr r0, r0, #0x00000800          \ set bit 11 (Z---) BTB
   bic  r0, r0, #0x00001000          \ set bit 12 (I) I-cache
   mcr p15, 0, r0, cr1, cr0, 0

   set    r1,#0xd4019018        \ physical address of gpio set register
   mov    r0,#0x400             \ mask for port bit
   str    r0,[r1]

   set    r1,#0xd4282c24        \ address of __sw_branch register
   mov    r0,#0x0
   str    r0,[r1]               \ clear register
   begin
      mov r3, #0x4000           \ delay loop constant
      begin
         subs  r3, r3, #1       \ delay loop
      = until
      ldr  r0, [r1]             \ read sw branch address
      cmp  r0, #0x0             \ contains an address?
      movne  pc, r0             \ yes, then branch
   again                        \ infinite loop
c;

: spin-install
   \ progress report
   [char] 2 emit
   \ get address of code fragment
   ['] spin                             ( va )
   \ convert virtual to physical; because core resets without an MMU
   >physical                            ( pa )
   \ install as reset handler in the vector table
   0 hw-install-handler                 ( )
   \ synchronise cache
   0 d# 4096 sync-cache
;

: spin-mpcore2
   spin-install
   mpcore2-reset
;
\ root=/dev/mmcblk0p2 lpj=5955584 rd.debug log_buf_len=1M user_debug=255 rd.break=cmdline systemd.log_level=debug 
\ systemd.log_target=console loglevel=7
: olpc-fth-boot-me
   " rw console=ttyS2,115200 console=tty0 root=/dev/mmcblk0p2 earlyprintk" expand$ to boot-file
   " nfs:\\192.168.2.127\home\darshan\NFS\zImage"    expand$ to boot-device
   \ " u:\boot\zImage"    expand$ to boot-device
   " u:\boot\output.img" expand$ to ramdisk
   \ visible unfreeze
   boot
;

: irqdef ( irq# -- )
  0 encode-int
  rot encode-int encode+
  1 encode-int encode+
  " interrupts" property
;

: irqdef2 ( irq# irq# -- )
  swap
  0 encode-int
  rot encode-int encode+
  1 encode-int encode+
  0 encode-int encode+
  rot encode-int encode+
  1 encode-int encode+
  " interrupts" property
;

: make-gmux-node  ( statreg maskreg irq# #irqs )
   new-device
      " interrupt-controller" name             ( maskreg statreg irq# #irqs )
      " mrvl,intc-nr-irqs" integer-property    ( maskreg statreg irq# )
      0 encode-int  rot encode-int encode+
        1 encode-int encode+
        " interrupts" property                 ( maskreg statreg )
      >r  4 encode-reg  r> 4 encode-reg encode+  " reg" property  ( )
      " mrvl,mmp3-mux-intc" +compatible
      0 0 " interrupt-controller" property
      1 " #interrupt-cells" integer-property
      " mux status" encode-string  " mux mask" encode-string  encode+ " reg-names" property
   finish-device
;

\ enable GIC
e000.0000 d4282c94 l!
fff0.0001 d4282c9c l!

0 d4282c24 l! \ clear SW_BRANCH register
essid VT_AY-1
wpa 88oo11oo88

\ enable all clocks
ffffffff d4050024 l!
ffffffff d4051024 l!
0003ffff d42828dc l!

ffffe001 d4282c9c l! \ PMR Init
210ec18 d4282988 l! \ PMUA_CC3_PJ

\ enable second core from WFI
\ h# 150 pmua@ h# f9ff.ffff and h# 150 pmua!
\ h# 2000.0000 h# 200 pmua!
\ h# e320f002 0 instruction!
\ h# 150 pmua@ h# fbff.ffff and h# 150 pmua!

\ h# 150 pmua@ h# fbff.ffff and h# 150 pmua!
\ h# 2000.0000 h# 200 pmua!
\ h# 150 pmua@ h# 0600.0000 or h# 150 pmua!


\ nuke ICU node
\ " /interrupt-controller" $delete-package

\ nuke ICU mux entries
\ " /interrupt-controller/interrupt-controller@128" $delete-package
\ " /interrupt-controller/interrupt-controller@150" $delete-package
\ " /interrupt-controller/interrupt-controller@154" $delete-package
\ " /interrupt-controller/interrupt-controller@158" $delete-package
\ " /interrupt-controller/interrupt-controller@15c" $delete-package
\ " /interrupt-controller/interrupt-controller@160" $delete-package
\ " /interrupt-controller/interrupt-controller@184" $delete-package
\ " /interrupt-controller/interrupt-controller@188" $delete-package
\ " /interrupt-controller/interrupt-controller@1bc" $delete-package
\ " /interrupt-controller/interrupt-controller@1c0" $delete-package
\ " /interrupt-controller/interrupt-controller@1c4" $delete-package
\ " /interrupt-controller/interrupt-controller@1c8" $delete-package
\ " /interrupt-controller/interrupt-controller@1cc" $delete-package
\ " /interrupt-controller/interrupt-controller@1d0" $delete-package

\ create GIC node
0 0  " e0001000"  " /" begin-package
  " interrupt-controller" device-name
  " arm,arm11mp-gic" +compatible
  0 0 " interrupt-controller" property
  1 " #address-cells" integer-property
  1 " #size-cells" integer-property
  3 " #interrupt-cells" integer-property
  h# e0001000 encode-int  h# 1000 encode-int encode+
  h# e0000100 encode-int encode+  h# 100 encode-int encode+  " reg" property

  : encode-unit  ( phys -- adr len )  push-hex (u.) pop-base  ;
  : decode-unit  ( adr len -- phys )  push-hex $number if 0  then pop-base  ;

  \ create mux nodes
  h# 150 h# 168     4     4 make-gmux-node \ intcmux4 - USB_CHARGER, PMIC, SPMI, CHRG_DTC_OUT
  h# 154 h# 16c     5     2 make-gmux-node \ intcmux5 - RTC_ALARM, RTC
  h# 1bc h# 1a4     6     3 make-gmux-node \ intcmux6 - ETHERNET, res, HSI_INT_3
  h# 1c0 h# 1a8     8     4 make-gmux-node \ intcmux8 - GC2000, res, GC300, MOLTRES_NGIC_2
  h# 158 h# 170 d# 17     5 make-gmux-node \ intcmux17 - TWSI2,3,4,5,6
  h# 1c4 h# 1ac d# 18     3 make-gmux-node \ intcmux18 - Res, HSI_INT_2, MOLTRES_NGIC_1
  h# 1c8 h# 1b0 d# 30     2 make-gmux-node \ intcmux30 - ISP_DMA, DXO_ISP
  h# 15c h# 174 d# 35 d# 31 make-gmux-node \ intcmux35 - MOLTRES_(various)  (different from MMP2)
  h# 1cc h# 1b4 d# 42     2 make-gmux-node \ intcmux42 - CCIC2, CCIC1
  h# 160 h# 178 d# 51     2 make-gmux-node \ intcmux51 - SSP1_SRDY, SSP3_SRDY
  h# 184 h# 17c d# 55     4 make-gmux-node \ intcmux55 - MMC5, res, res, HSI_INT_1
  h# 188 h# 180 d# 57 d# 20 make-gmux-node \ intcmux57 - (various)
  h# 1d0 h# 1b8 d# 58     5 make-gmux-node \ intcmux58 - MSP_CARD, KERMIT_INT_0, KERMIT_INT_1, res, HSI_INT_0
  h# 128 h# 11c d# 48 d# 24 make-gmux-node \ DMA mux - 16 PDMA, 4 ADMA, 2 VDMA channels
end-package
dev /
  " /interrupt-controller@e0001000" encode-phandle " interrupt-parent" property
dend

\ modify all irqs to use 3 cells instead of 1
dev /timer  d irqdef  dend
\ dev /wakeup-rtc  1 0 irqdef2  dend
\ dev /thermal  b irqdef  dend
\ dev /audio  2 irqdef  dend
dev /sspa  3 irqdef  dend
\ dev /adma@c0ffd800  12 13 irqdef2  dend
\ dev /adma@c0ffd900  14 15 irqdef2  dend
\ dev /camera  1 irqdef  dend
dev /ap-sp  28 irqdef  dend
dev /usb  2c irqdef  dend
dev /ec-spi 14 irqdef  dend
\ dev /sd/sdhci@d4217000  0 irqdef  dend
dev /sd/sdhci@d4280000  27 irqdef  dend
dev /sd/sdhci@d4281000  35 irqdef  dend
dev /sd/sdhci@d4280800  34 irqdef  dend
\ dev /gpu  0 2 irqdef2  dend
dev /display  29 irqdef  dend
dev /vmeta  1a irqdef  dend
dev /flash  0 irqdef  dend
dev /uart@d4016000  2e irqdef  dend
dev /uart@d4030000  1b irqdef  dend
dev /uart@d4017000  1c irqdef  dend
dev /uart@d4018000  18 irqdef  dend
dev /i2c@d4034000  4 irqdef  dend
dev /i2c@d4033000  2 irqdef  dend
dev /i2c@d4031000  0 irqdef  dend
dev /i2c@d4011000  7 irqdef  dend
dev /dma  30 irqdef  dend
dev /gpio  31 irqdef  dend

\ modify all mux irq users to not point to ICU node
dev /sd/sdhci@d4217000
  " /interrupt-controller@e0001000/interrupt-controller@184" encode-phandle " interrupt-parent" property
dend
dev /camera@d420a000
  " /interrupt-controller@e0001000/interrupt-controller@1cc" encode-phandle " interrupt-parent" property
dend
dev /adma@c0ffd800
  " /interrupt-controller@e0001000/interrupt-controller@128" encode-phandle " interrupt-parent" property
dend
dev /adma@c0ffd900
  " /interrupt-controller@e0001000/interrupt-controller@128" encode-phandle " interrupt-parent" property
dend
dev /thermal
  " /interrupt-controller@e0001000/interrupt-controller@188" encode-phandle " interrupt-parent" property
dend
dev /wakeup-rtc
  " /interrupt-controller@e0001000/interrupt-controller@154" encode-phandle " interrupt-parent" property
dend
dev /gpu
  " /interrupt-controller@e0001000/interrupt-controller@1c0" encode-phandle " interrupt-parent" property
dend
dev /i2c@d4034000
  " /interrupt-controller@e0001000/interrupt-controller@158" encode-phandle " interrupt-parent" property
dend
dev /i2c@d4033000
  " /interrupt-controller@e0001000/interrupt-controller@158" encode-phandle " interrupt-parent" property
dend
dev /i2c@d4031000
  " /interrupt-controller@e0001000/interrupt-controller@158" encode-phandle " interrupt-parent" property
dend

spin-mpcore2
olpc-fth-boot-me
