	.text
	.set noreorder
	.globl	deep_stub
deep_stub:
	.word	0x41e00000	/* stub magic */
	.word	0
	.short	0x0000		/* version */
	.short	0x0000		/* flags */
	.ascii	"deep\0\0\0\0"
	.align	2

	.word	0
	.word	0

