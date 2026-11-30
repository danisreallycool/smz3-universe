; Co-op: a partner's chests and doors open in front of the player standing in their room (docs/coop/S2_ALTTP_SHARING.md).
; Included by puppet.asm; PuppetFrame calls LiveOpen every frame, after the game's frame.
; The host writes, while the player is indoors and the game is settled:
;   $7F7780 (word) the room the next two words are for ($A0)
;   $7F7782 (word) the room's shared chest bits as $0402 has them ($0100-$2000, chests and big key locks by index)
;   $7F7784 (word) the room's shared door bits as $0400 has them ($8000 >> slot, slots 0-3)
;   $7F7786 (byte) 1 when a neighbour room's doors changed: its doors may open one of this room's from the other side
; and the give hook adds $7F7746, the chests whose item it just gave in room $7F7744.
; LiveOpen does one thing a frame, only in the dungeon module ($10 = 07) at submodule 0: draws a chest opened (no item),
; or opens a door at once with the game's own OpenCrackedDoor (no key spent), then saves the room's word as the game does.
; In the overworld ($10 = 09, submodule 0) it draws a bombed entrance whose flag came from a partner (LiveOverworld).
; Scratch: $7F7790-$7F77B7 and $7F77C0-$7F77EF (what the neighbour check overwrites, kept and put back).

LiveOpen:
    PHP
    REP #$30
    PHA : PHX : PHY
    PHB
    SEP #$20
    LDA.b #$00 : PHA : PLB       ; data bank 00: the game's tables and the low work RAM, as the routines called expect
    LDA.b $11 : BNE .out
    LDA.b $10 : CMP.b #$09 : BNE +
    REP #$30
    JSR LiveOverworld
    BRA .out
+   CMP.b #$07 : BNE .out
    REP #$30
    LDA.l $7F7786 : AND.w #$00FF : BEQ +
        JSR LiveNeighbours : BCS .out
    +
    JSR LiveChests : BCS .out
    LDA.l $7F7780 : CMP.b $A0 : BNE .out
    LDA.l $7F7784 : AND.w #$F000 : STA.b $00
    LDA.w $0400 : TRB.b $00
    JSR LiveDoors
.out
    REP #$30
    PLB
    PLY : PLX : PLA
    PLP
    RTL

; The lowest chest to open, drawn opened: carry set when this frame did something
LiveChests:
    STZ.b $00
    LDA.l $7F7780 : CMP.b $A0 : BNE +
    LDA.l $7F7782 : STA.b $00
+   LDA.l $7F7746 : BEQ ++
    LDA.l $7F7744 : CMP.b $A0 : BEQ +
    LDA.w #$0000 : STA.l $7F7746   ; the player left that room: its saved word takes the bit
    BRA ++
+   LDA.l $7F7746 : TSB.b $00
++  LDA.w #$0000 : LDX.w $0498 : BEQ +   ; the room's chests and big key locks: bits $0100 up
-   ASL : ORA.w #$0100 : DEX : DEX : BNE -
+   AND.b $00 : STA.b $00
    LDA.w $0402 : TRB.b $00
    LDA.b $00 : BNE + : CLC : RTS : +
    LDX.w #$0000 : LDA.w #$0100
-   BIT.b $00 : BNE + : ASL : INX : INX : BRA - : +
    STA.b $02                    ; its bit
    STX.b $08                    ; its index * 2
    LDA.w $06E0,X : BNE + : JMP .flag : +   ; 0: nothing drawn for it
    STA.b $04
    LDA.w $1000 : CMP.w #$0080 : BCC + : CLC : RTS : +   ; the tile upload list is full this frame
    LDA.b $04 : BPL +
        AND.w #$7FFF : LSR : TAY        ; a big key lock: floor tiles, no attributes
        LDX.w $046A : LDA.w #$0000 : JSR .square
        JMP .drawn
+   LSR : STA.b $06
    CLC : ADC.w #$0080 : TAX            ; a big chest's attributes reach the third row
    LDA.l $7F2000,X : AND.w #$00FF : STA.b $0C
    LDA.b $08 : LSR : CLC : ADC.w #$0058 : CMP.b $0C : BEQ .big
    LDY.b $06 : LDX.w #$14A4 : LDA.w #$2727 : JSR .square
    BRA .drawn
.big
    LDA.w #$14C4 : STA.b $0E            ; four columns of three tiles
    LDY.b $06
-   LDX.b $0E : LDA.w $9B52,X : JSR LivePutTile
    TYA : CLC : ADC.w #$0040 : TAY
    LDX.b $0E : LDA.w $9B54,X : JSR LivePutTile
    TYA : CLC : ADC.w #$0040 : TAY
    LDX.b $0E : LDA.w $9B56,X : JSR LivePutTile
    TYA : SEC : SBC.w #$007F : TAY
    LDA.b $0E : CLC : ADC.w #$0006 : STA.b $0E
    CMP.w #$14DC : BCC -
    LDX.b $06 : LDA.w #$2727
    STA.l $7F2000,X : STA.l $7F2002,X
    STA.l $7F2040,X : STA.l $7F2042,X
    STA.l $7F2080,X : STA.l $7F2082,X
.drawn
    SEP #$20
    LDA.b #$01 : STA.b $14
    LDA.w $012F : BNE + : LDA.b #$0E : STA.w $012F : +
    REP #$20
.flag
    LDA.b $02 : TSB.w $0402
    EOR.w #$FFFF : AND.l $7F7746 : STA.l $7F7746
    JSR LiveSaveRoom
    SEC : RTS
; 2x2 tiles at tilemap position Y from the game's tile data $9B52+X (column by column), attribute word A
.square
    STA.b $0C : STY.b $0A : STX.b $0E
    LDA.w $9B52,X : JSR LivePutTile
    TYA : CLC : ADC.w #$0040 : TAY : LDX.b $0E : LDA.w $9B54,X : JSR LivePutTile
    LDY.b $0A : INY : LDX.b $0E : LDA.w $9B56,X : JSR LivePutTile
    TYA : CLC : ADC.w #$0040 : TAY : LDX.b $0E : LDA.w $9B58,X : JSR LivePutTile
    LDX.b $0A : LDA.b $0C
    STA.l $7F2000,X : STA.l $7F2040,X
    RTS

; Tile A at tilemap position Y: into the room's tilemap and the NMI's upload list (Dungeon_MapVramAddr's address)
LivePutTile:
    PHA
    TYA : ASL : TAX : PLA : STA.l $7E2000,X
    PHA
    TXA : AND.w #$0040 : ASL #4 : STA.b $08
    TXA : AND.w #$303F : LSR : TSB.b $08
    TXA : AND.w #$0F80 : LSR #2 : TSB.b $08
    LDX.w $1000
    LDA.b $08 : XBA : STA.w $1002,X
    LDA.w #$0100 : STA.w $1004,X
    PLA : STA.w $1006,X
    LDA.w #$FFFF : STA.w $1008,X
    TXA : CLC : ADC.w #$0006 : STA.w $1000
    RTS

; The room's word in the save block, as Dung_SaveDataForCurrentRoom writes it
LiveSaveRoom:
    LDA.b $A0 : ASL : TAX
    LDA.w $0402 : LSR #4 : STA.b $0A
    LDA.w $0400 : AND.w #$F000 : ORA.w $0408 : ORA.b $0A
    STA.l $7EF000,X
    RTS

; Door bits $00 ($8000 >> slot): open the first that is a closed key, big key or cracked door; carry set if one did
LiveDoors:
    LDA.b $00 : BNE + : CLC : RTS : +
    LDY.w #$0000
-   LDA.w $98C0,Y : BIT.b $00 : BEQ +
    TYX : JSR LiveDoor : BCS .done
    TYA : CLC : ADC.w #$0010 : TAX : JSR LiveDoor : BCS .done
+   INY : INY : CPY.w #$0008 : BCC -
    CLC
.done
    RTS

; Door X/2 of the room's list, opened if it is one a key, the big key or a bomb opens and it is still closed
LiveDoor:
    STX.b $04
    LDX.w #$0000
-   LDA.w $19A0,X : BEQ .no            ; the list ends before it
    CPX.b $04 : BEQ +
    INX : INX : CPX.w #$0020 : BCC -
    BRA .no
+   LDA.w $1980,X : AND.w #$00FE
    CMP.w #$001C : BCC .no             ; 1C small key, 1E big key, 20-26 locked stairs, 28 dash wall, 2A and 2E bomb walls
    CMP.w #$002C : BEQ .no
    CMP.w #$0030 : BCS .no
    LDA.w $19A0,X : LSR : CLC : ADC.w #$0041 : STA.b $06   ; closed: $F0 + its index at (address / 2) + 65
    TXA : LSR : ORA.w #$00F0 : STA.b $08
    LDX.b $06 : LDA.l $7F2000,X : AND.w #$00FF : CMP.b $08 : BNE .no
    LDA.b $18 : AND.w #$00FF : BNE .busy   ; the overlay upload is taken this frame
    LDA.b $06 : STA.w $068E
    PHY
    JSL $81D467                        ; OpenCrackedDoor: the door open at once, $0400 and $068C, tiles and attributes
    REP #$30
    PLY
    JSR LiveSaveRoom
.busy
    SEC : RTS
.no
    CLC : RTS

; A neighbour's doors changed: the room load's check of the four neighbours again ($01:B759, as Dungeon_LoadRoom calls
; it), keeping everything it writes, and the doors it would open from the other side opened
LiveNeighbours:
    LDA.b $18 : AND.w #$00FF : BEQ + : SEC : RTS : +   ; it borrows $1100, the overlay list
    LDA.w $068C : STA.l $7F7790
    LDA.w $0468 : STA.l $7F7792
    LDA.b $B7 : STA.l $7F7794
    LDA.b $B9 : STA.l $7F7796
    LDX.w #$002E
-   LDA.w $1100,X : STA.l $7F77C0,X : DEX : DEX : BPL -
    LDX.w #$001E                       ; the door list as the room load has it while it checks: from the room data
-   LDA.w $19A0,X : STA.l $7F7798,X : DEX : DEX : BPL -
    LDX.b $A0 : JSL .doors
    REP #$30
    LDX.w #$0000
-   STZ.w $19A0,X
    LDA.w $1110,X : CMP.w #$FFFF : BEQ +
    STA.w $19A0,X : INX : INX : CPX.w #$0020 : BCC -
+   LDA.b $A0 : DEC : TAX : AND.w #$000F : CMP.w #$000F : BEQ + : LDA.w #$0024 : JSL .check : +
    REP #$30 : LDA.b $A0 : INC : TAX : AND.w #$000F : BEQ + : LDA.w #$0018 : JSL .check : +
    REP #$30 : LDA.b $A0 : SEC : SBC.w #$0010 : TAX : BMI + : LDA.w #$000C : JSL .check : +
    REP #$30 : LDA.b $A0 : CLC : ADC.w #$0010 : TAX : CMP.w #$0140 : BCS + : LDA.w #$0000 : JSL .check : +
    REP #$30
    LDA.l $7F7790 : EOR.w #$FFFF : AND.w $068C : AND.w #$F000 : STA.b $00
    LDA.l $7F7790 : STA.w $068C
    LDA.l $7F7792 : STA.w $0468
    LDA.l $7F7794 : STA.b $B7
    LDA.l $7F7796 : STA.b $B9
    LDX.w #$002E
-   LDA.l $7F77C0,X : STA.w $1100,X : DEX : DEX : BPL -
    LDX.w #$001E
-   LDA.l $7F7798,X : STA.w $19A0,X : DEX : DEX : BPL -
    LDA.w $0400 : TRB.b $00
    JSR LiveDoors : BCS +              ; one opened: look again next frame
    SEP #$20 : LDA.b #$00 : STA.l $7F7786 : REP #$20
    CLC
+   RTS
; Dungeon_CheckAdjacentRoomsForOpenDoors (A side, X room) and Dungeon_LoadAdjacentRoomDoors (X room: its list at $1110)
; end with RTS: they return through the RTL at $81:D50D
.check
    PEA.w $D50C
    JML $81B759
.doors
    PEA.w $D50C
    JML $81B7EF

; The overworld area's bombed entrance ($7EF280 + area, bit 1) its tilemap does not show yet: drawn as the area load does
; (Overworld_HandleOverlaysAndBombDoors, map16 $0DB4 and $0DB5 at kSecondaryOverlayPerOw[area], $02:EB29)
LiveOverworld:
    LDA.b $8A : AND.w #$00FF : CMP.w #$0080 : BCS .no : TAX
    LDA.l $7EF280,X : AND.w #$0002 : BEQ .no
    TXA : ASL : TAX : LDA.l $82EB29,X : BEQ .no
    TAY : TAX : LDA.l $7E2000,X : CMP.w #$0DB4 : BEQ .no
    LDA.w $1000 : CMP.w #$00C0 : BCS .no   ; the upload list's room: two map16 tiles
    TYX : LDA.w #$0DB4 : JSR LiveMap16
    TYA : INC : INC : TAX : LDA.w #$0DB5 : JSR LiveMap16
    SEP #$20
    LDA.b #$01 : STA.b $14
    LDA.b #$1B : STA.w $012F           ; the secret's sound
    REP #$20
.no
    RTS

; Map16 tile A at byte position X of the overworld tilemap, and its four tiles into the upload list (as
; Overworld_AlterTileHardcore, $1B:C9DE)
LiveMap16:
    STA.l $7E2000,X
    ASL #3 : STA.b $0C
    TXA : AND.w #$003F : CMP.w #$0020 : LDA.w #$0000 : BCC + : LDA.w #$0400 : + : STA.b $02
    TXA : AND.w #$0FFF : CMP.w #$0800 : BCC + : LDA.w #$0800 : TSB.b $02 : +
    TXA : AND.w #$001F : TSB.b $02
    TXA : AND.w #$0780 : LSR : TSB.b $02
    PHY
    LDY.w $1000
    LDA.b $02 : XBA : STA.w $1002,Y
    LDA.b $02 : CLC : ADC.w #$0020 : XBA : STA.w $100A,Y
    LDA.w #$0300 : STA.w $1004,Y : STA.w $100C,Y
    LDX.b $0C
    LDA.l $8F8000,X : STA.w $1006,Y
    LDA.l $8F8002,X : STA.w $1008,Y
    LDA.l $8F8004,X : STA.w $100E,Y
    LDA.l $8F8006,X : STA.w $1010,Y
    LDA.w #$FFFF : STA.w $1012,Y
    TYA : CLC : ADC.w #$0010 : STA.w $1000
    PLY
    RTS
