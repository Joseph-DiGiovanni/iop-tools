	.text
	.globl	start
start:	jal	nowhere
	jal	elsewhere
	la	$2,room
	.comm	room,64
