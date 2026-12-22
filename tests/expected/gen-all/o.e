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

	.extern		_start
	.word		_start
	.extern		_retonly2
	.word		_retonly2
	.extern		timer_exit
	.word		timer_exit
	.extern		timer_reserved
	.word		timer_reserved
	.extern		timer_alloc
	.word		timer_alloc
	.extern		timer_free
	.word		timer_free
	.extern		debug_hook
	.word		debug_hook
	.extern		timer_test
	.word		timer_test
	.extern		get
	.word		get

	.word	0

