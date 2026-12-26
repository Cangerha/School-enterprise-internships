#源文件路径
src = ./src/*.c
#可执行程序
target = ./bin/main
#头文件路径
inc = -I ./inc/
#库文件路径
LDFLAG = -L ./lib/
#链接库的选择
lib = -lpthread -ljpeg -lapi_v4l2_arm1
#编译器的选择
CC = arm-linux-gcc


#工程构建执行主语句
$(target):main.c $(src)
	mkdir -p $(dir $(target))
	$(CC) main.c $(src) -o $(target) $(inc) $(LDFLAG) $(lib)

#清空工程文件命令
clean:
	rm $(target)
	