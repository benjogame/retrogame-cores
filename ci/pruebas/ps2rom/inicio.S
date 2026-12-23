# Arranque de la ROM de prueba. Los dos procesadores del PS2 empiezan aquí: el IOP se queda esperando
# y el EE copia el programa a memoria y lo ejecuta. No contiene nada de la BIOS de Sony.
	.set noreorder
	.set noat
	.section .inicio, "ax"
	.globl _start
_start:
	mfc0	$8, $15			# PRId: el EE responde 0x2Exx
	nop
	srl	$8, $8, 8
	andi	$8, $8, 0xFF
	addiu	$9, $0, 0x2E
	beq	$8, $9, ee
	nop
iop:	b	iop
	nop
ee:	lui	$8, 0x7001		# CU0-CU2, sin interrupciones, vectores en RAM
	mtc0	$8, $12
	sync.p
	# Vector de excepciones: salta la instrucción que la causó (se usa con SetGsCrt) y cuenta.
	la	$9, vector
	la	$10, vector_fin
	lui	$11, 0x8000
	ori	$11, $11, 0x180
1:	lw	$12, 0($9)
	sw	$12, 0($11)
	addiu	$9, $9, 4
	bne	$9, $10, 1b
	addiu	$11, $11, 4
	la	$9, _carga
	la	$10, _texto
	la	$11, _fin_datos
2:	lq	$12, 0($9)
	sq	$12, 0($10)
	addiu	$10, $10, 16
	sltu	$1, $10, $11
	bne	$1, $0, 2b
	addiu	$9, $9, 16
	la	$11, _fin
3:	sq	$0, 0($10)
	addiu	$10, $10, 16
	sltu	$1, $10, $11
	bne	$1, $0, 3b
	nop
	li	$29, 0x80200000
	la	$25, principal
	jr	$25
	nop
vector:
	lui	$26, 0x800F
	lw	$27, 0x10($26)
	addiu	$27, $27, 1
	sw	$27, 0x10($26)
	mfc0	$26, $14
	addiu	$26, $26, 4
	mtc0	$26, $14
	sync.p
	eret
	nop
vector_fin:
