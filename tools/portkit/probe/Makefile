answer: answer.o
	cc -o $@ $<

answer.o: answer.c
	cc -MMD -MF answer.d -MT $@ -c -o $@ $<

-include answer.d
