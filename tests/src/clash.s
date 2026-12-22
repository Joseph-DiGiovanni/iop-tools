	# Symbols that iopfixup defines itself.
	.text
	.globl	start
	.globl	_end
start:	jr	$31
	.data
_end:	.word	0
