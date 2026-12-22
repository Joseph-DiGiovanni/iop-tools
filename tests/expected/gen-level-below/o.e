	.text
	.set noreorder
	.globl	mytimer_entry
mytimer_entry:
	.word	0x41c00000
	.word	0
	.short	0x010c		/* version */
	.short	0x0000		/* flags */
	.ascii	"mytimer\0"
	.align	2

	.word		_retonly
	.word		_retonly
	.word		_retonly
	.word		_retonly
	.word		_retonly
	.word		_retonly
	.word		_retonly
	.word		_retonly
	.word		_retonly

	.word	0

_retonly:	j	$31
	nop

