	# No Module and no function "start", sections without a place and all relocations.
	.section .init,"ax"
	jal	first
	nop
	.text
	.globl	first
	.globl	_start
first:	lui	$2,%hi(word+0x9000)
	lw	$2,%lo(word+0x9000)($2)
	lw	$3,small
_start:	jr	$31
	nop
	.data
	.globl	word
word:	.word	first+4, word, end, small
	.half	1
	.sdata
	.globl	small
small:	.word	3
	.section .extra,"aw"
	.word	word
	.section .comment
	.ascii	"text"
	.bss
room:	.space	20
	.comm	shared,8
