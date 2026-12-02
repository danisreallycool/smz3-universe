; Co-op: a partner's chests and doors open in front of the player standing in their room (docs/coop/S2_ALTTP_SHARING.md).
; Included by puppet.asm; PuppetFrame calls LiveOpen every frame, after the game's frame.
; The host writes, while the player is indoors and the game is settled:
;   $7F7780 (word) the room the next two words are for ($A0)
;   $7F7782 (word) the room's shared chest bits as $0402 has them ($0100-$2000, chests and big key locks by index)
;   $7F7784 (word) the room's shared door bits as $0400 has them ($8000 >> slot, slots 0-3)
;   $7F7786 (byte) 1 when a neighbour room's doors changed: its doors may open one of this room's from the other side
; and the give hook adds $7F7746, the chests whose item it just gave in room $7F7744.
; LiveOpen does one thing a frame, only in the dungeon module ($10 = 07) at submodule 0: draws a chest opened (no item),
; or opens a door with the game's own routines (no key spent): key, big key and bombable doors at once (OpenCrackedDoor),
; a curtain as a sword slash cuts it, a big blast wall by the room's own switch routine (its explosion plays). Door bits
; it has no way to open (shutters and the like) go to $7F7788 (word, ORed) for the host's notice.
; In the overworld ($10 = 09, submodule 0) it draws a bombed entrance whose flag came from a partner (LiveOverworld), and
; an area event's overlay in three steps with the host ($7F778A): 1 the host saw the area's event bit come and kept the
; map16 tilemap, LiveOverworld runs the area load's Overworld_LoadEventOverlay ($87:FAE2) and answers 2; the host lists
; the cells it changed that are on screen at $7F7800 (words, byte positions; $7F778C how many) and writes 3; LiveOverworld
; draws them, a few a frame ($7F778E the next one), and writes 0. $7F778B is the area the steps are for. Step 4 is
; step 3 for a partner's changed cells (smz_cells_play): the same drawing without the secret's sound.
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
++  JSR LiveChestBits : AND.b $00 : STA.b $00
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

; Door bits $00 ($8000 >> slot): open the first closed door LiveDoor opens; carry set if one did (or waits a frame)
LiveDoors:
    LDA.b $00 : BNE + : CLC : RTS : +
    LDY.w #$0000
-   LDA.w $98C0,Y : BIT.b $00 : BEQ +
    STZ.b $0A
    TYX : JSR LiveDoor : BCS .done
    TYA : CLC : ADC.w #$0010 : TAX : JSR LiveDoor : BCS .done
    LDA.b $0A : BEQ +                  ; a closed door of a kind it does not open, and not open from the other side:
    LDA.w $98C0,Y : BIT.w $068C : BNE +   ; the host's notice
    ORA.l $7F7788 : STA.l $7F7788
+   INY : INY : CPY.w #$0008 : BCC -
    CLC
.done
    RTS

; Door X/2 of the room's list, opened if it is one a key, the big key, a bomb or a sword opens and it is still closed,
; or a big blast wall whose switch has not gone off here
LiveDoor:
    STX.b $04
    LDX.w #$0000
-   LDA.w $19A0,X : BEQ .no            ; the list ends before it
    CPX.b $04 : BEQ +
    INX : INX : CPX.w #$0020 : BCC -
    BRA .no
+   LDA.w $1980,X : AND.w #$00FE : STA.b $02
    CMP.w #$0030 : BEQ .blast
    CMP.w #$0032 : BEQ +               ; 32 curtain
    CMP.w #$001C : BCC .other          ; 1C small key, 1E big key, 20-26 locked stairs, 28 dash wall, 2A and 2E bomb walls
    CMP.w #$002C : BEQ .other
    CMP.w #$0030 : BCS .other
+   LDA.w $19A0,X : LSR : CLC : ADC.w #$0041 : STA.b $06   ; closed: $F0 + its index at (address / 2) + 65
    TXA : LSR : ORA.w #$00F0 : STA.b $08
    LDX.b $06 : LDA.l $7F2000,X : AND.w #$00FF : CMP.b $08 : BNE .no
    LDA.b $18 : AND.w #$00FF : BNE .busy   ; the overlay upload is taken this frame
    PHY
    LDA.b $02 : CMP.w #$0032 : BEQ .curtain
    LDA.b $06 : STA.w $068E
    JSL $81D467                        ; OpenCrackedDoor: the door open at once, $0400 and $068C, tiles and attributes
    BRA .opened
.curtain
    STZ.b $0C                          ; the slash's own path from the curtain's attribute on ($01:D18A, after the sword
    LDX.b $06                          ; check): $0400 and $068C, the cut tiles and attributes, the overlay upload
    JSL $81D18A
.opened
    REP #$30
    PLY
    JSR LiveSaveRoom
.busy
    SEC : RTS
.other
    INC.b $0A
.no
    CLC : RTS
.blast
    LDA.w $0454 : BNE .busy            ; a wall is blowing up already
    LDX.w #$0000                       ; the room's tag 20 (floor switch) or 28 (pull switch) blows it up: still set
-   LDA.b $AE,X : AND.w #$00FF         ; means it has not gone off here
    CMP.w #$0020 : BEQ +
    CMP.w #$0028 : BEQ +
    INX : CPX.w #$0002 : BCC -
    BRA .other
+   STX.b $0E
    PHY
    JSL .blastWall
    REP #$30
    PLY
    SEC : RTS
; Dung_TagRoutine_BlastWallStuff ($01:C68A, past the switch test; $0E the tag): the explosion and the wall cleared over
; the next frames by the game, which sets the door's bit and the quadrants as for a switch. It ends with RTS.
.blastWall
    PEA.w $D50C
    JML $81C68A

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
    JSR LiveOwEvent : BCC + : RTS : +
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

; The area event steps of the header ($7F778A): carry set when this frame did one
LiveOwEvent:
    LDA.l $7F778A : AND.w #$00FF : BEQ .none
    STA.b $00
    LDA.l $7F778B : EOR.b $8A : AND.w #$00FF : BNE .drop   ; the player left the area: its load drew it
    LDA.b $00 : CMP.w #$0001 : BEQ .overlay
    CMP.w #$0003 : BEQ .cells
    CMP.w #$0004 : BEQ .cells          ; a partner's cut bushes and the like: the same drawing, no secret's sound
.none
    CLC : RTS
.drop
    SEP #$20 : LDA.b #$00 : STA.l $7F778A : REP #$20
    CLC : RTS
.overlay
    SEP #$30
    LDX.b $8A
    JSL $87FAE2                        ; Overworld_LoadEventOverlay: the event's map16 tiles into $7E2000
    LDA.b #$02 : STA.l $7F778A
    REP #$30
    SEC : RTS
.cells
    LDA.l $7F778E : CMP.l $7F778C : BCS .end
    LDA.w $1000 : CMP.w #$00C0 : BCS .later   ; the upload list's room
    LDA.l $7F778E : ASL : TAX : LDA.l $7F7800,X : TAX
    LDA.l $7E2000,X : JSR LiveMap16
    LDA.l $7F778E : INC : STA.l $7F778E
    BRA .cells
.end
    SEP #$20
    LDA.l $7F778A : CMP.b #$03 : BNE +
    LDA.b #$1B : STA.w $012F           ; the secret's sound
+   LDA.b #$00 : STA.l $7F778A
    REP #$20
.later
    SEP #$20 : LDA.b #$01 : STA.b $14 : REP #$20
    SEC : RTS

; The bits of $0402 that are the room's chests and big key locks ($0100 up, as many as $0498 counts)
LiveChestBits:
    LDA.w #$0000 : LDX.w $0498 : BEQ +
-   ASL : ORA.w #$0100 : DEX : DEX : BNE -
+   RTS

; The give hook's check of a location's bit (16-bit, data bank 7E): $7F7742 the bit, $7F7744 the room ($8000 + area for an
; overworld area's item). Carry set when the player has it already (nothing to give). Else it is marked taken now: a
; chest of the room the player stands in goes to $7F7746 for LiveChests; an item of that room ($0402 bits past the
; chests: heart pieces, a heart container, an item under a torch, an NPC's gift) is set in $0402 and the save, and its
; sprite, if it lies there, goes away; an overworld area's item is set in $7EF280 + area, and its sprite goes away if the
; player is in that area.
GiveMark:
    LDA.l $7F7742 : BNE + : JMP .give : +
    LDA.l $7F7744 : BPL .room
    AND.w #$00FF : TAX
    SEP #$20
    LDA.l $7EF280,X : AND.l $7F7742 : BNE .had
    LDA.l $7EF280,X : ORA.l $7F7742 : STA.l $7EF280,X
    LDA.w $0010 : CMP.b #$09 : BNE .give8
    TXA : CMP.w $008A : BNE .give8
    REP #$20
    LDA.w #$0000 : JSR LiveKillItems
    BRA .give
.had
    REP #$20
    LDA.w #$0000 : STA.l $7F7742
    SEC : RTS
.give8
    REP #$20
    BRA .give
.room
    LDA.w $0010 : AND.w #$00FF : CMP.w #$0007 : BNE .give
    LDA.l $7F7744 : CMP.w $00A0 : BNE .give
    LDA.l $7F7742 : AND.w $0402 : BNE .had
    JSR LiveChestBits : AND.l $7F7742 : BEQ .item
    LDA.l $7F7742 : ORA.l $7F7746 : STA.l $7F7746
    BRA .give
.item
    LDA.l $7F7742 : TSB.w $0402
    JSR LiveKillItems
    JSR LiveSaveRoom
.give
    LDA.w #$0000 : STA.l $7F7742
    CLC : RTS

; Item sprites lying here whose bit is A ($0402; 0 in the overworld: any) taken away as their pickup does (state 0):
; EB heart piece and EA heart container (bit $2000 if its x high byte is odd, else $4000; $8000 for a boss's container,
; sprite_A set), 3B item under a torch indoors (bit $4000 for the room's first, $2000 for its second)
LiveKillItems:
    STA.b $00
    LDX.w #$000F
-   LDA.w $0DD0,X : AND.w #$00FF : BEQ .next
    LDA.w $0E20,X : AND.w #$00FF
    CMP.w #$00EB : BEQ .piece
    CMP.w #$00EA : BEQ .container
    CMP.w #$003B : BNE .next
    LDA.b $1B : AND.w #$00FF : BEQ .next
    LDA.w $0DC0,X : AND.w #$00FF : CMP.w #$0002 : BCS .next   ; 0 book, 1 item under a torch (2 lumberjack tree)
    LDA.w $0CBA,X : AND.w #$00FF : BEQ .first
    LDA.w #$2000 : BRA .match
.container
    LDA.w $0D90,X : AND.w #$00FF : BEQ .piece
    LDA.w #$8000 : BRA .match
.piece
    LDA.w $0D30,X : AND.w #$0001 : BEQ .first
    LDA.w #$2000 : BRA .match
.first
    LDA.w #$4000
.match
    LDY.b $00 : BEQ .kill
    CMP.b $00 : BNE .next
.kill
    SEP #$20 : STZ.w $0DD0,X : REP #$20
.next
    DEX : BPL -
    RTS

; A partner's torch (smz_torch_play): $7F7AF0 = $C0 | t asks for torch t of the room to be lit with the game's own
; Dungeon_LightTorch ($01:F3EA), in the dungeon module at submodule 0; it is cleared once done.
LiveTorch:
    PHP
    SEP #$30
    LDA.l $7F7AF0 : BEQ .out
    LDA.l $7E0010 : CMP.b #$07 : BNE .out
    LDA.l $7E0011 : BNE .out
    LDA.l $7F7AF0 : STA.l $7E0333
    LDA.b #$00 : STA.l $7F7AF0
    PHB : PHK : PLB
    JSL $81F3EA
    PLB
.out
    PLP
    RTL
