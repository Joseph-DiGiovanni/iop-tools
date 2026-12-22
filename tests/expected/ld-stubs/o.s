	.text
	.set noreorder

/* ------------ mytimer ------------ */
	.globl	mytimer_stub
mytimer_stub:
	.word	0x41e00000	/* stub magic */
	.word	0
	.short	0x010c		/* version */
	.short	0x0000		/* flags */
	.ascii	"mytimer\0"
	.align	2

	.globl		timer_init
timer_init:
	j	$31
	addiu	$0, $0, 0

	.globl		timer_alloc
timer_alloc:
	j	$31
	addiu	$0, $0, 4

	.globl		timer_get
timer_get:
	j	$31
	addiu	$0, $0, 8

	.word	0
	.word	0

