# Use the official Ubuntu 14.04 image as the base
FROM ubuntu:14.04 as builder

# Set the working directory inside the container
WORKDIR /app


RUN apt update -y && echo SEARCH && apt search librencode-dev && apt-get install build-essential zlib1g-dev libqrencode-dev -y 
COPY . .
RUN cd /app/src && make install

FROM ubuntu:14.04
WORKDIR /app/area

COPY --from=builder /app/bin /app/bin
COPY --from=builder /app/area/rom /app/bin/balderdash
COPY --from=builder /usr/lib/x86_64-linux-gnu/libqrencode.so* /usr/lib/x86_64-linux-gnu/
RUN ldconfig

EXPOSE 9000


CMD ["/app/bin/balderdash", "-f", "/app/area/mud.cfg"]
