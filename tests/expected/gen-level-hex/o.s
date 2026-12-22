	.text
	.set noreorder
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

	.globl		timer_reinit
timer_reinit:
	j	$31
	addiu	$0, $0, 1

	.globl		timer_exit
timer_exit:
	j	$31
	addiu	$0, $0, 2

	.globl		timer_reserved
timer_reserved:
	j	$31
	addiu	$0, $0, 3

	.globl		timer_alloc
timer_alloc:
	j	$31
	addiu	$0, $0, 4

	.globl		timer_free
timer_free:
	j	$31
	addiu	$0, $0, 5

	.globl		timer_debug
timer_debug:
	j	$31
	addiu	$0, $0, 6

	.globl		timer_test
timer_test:
	j	$31
	addiu	$0, $0, 7

	.globl		timer_get
timer_get:
	j	$31
	addiu	$0, $0, 8

	.word	0
	.word	0

