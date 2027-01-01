# The chat server in a small image. Build it from the top folder:
#   docker build -f apps/chat/Dockerfile -t manglish-chat .
#   docker run -p 8080:8080 --ulimit nofile=65536 manglish-chat
FROM gcc:13-bookworm AS build
WORKDIR /src
COPY build.sh ./
COPY src src
COPY apps/chat apps/chat
RUN ./build.sh && ./manglish build apps/chat/main.mang -o chat

FROM debian:bookworm-slim
COPY --from=build /usr/local/lib64/libstdc++.so.6 /usr/local/lib64/libgcc_s.so.1 /usr/local/lib/
COPY --from=build /src/chat /usr/local/bin/chat
RUN ldconfig
USER nobody
ENV HOST=0.0.0.0 PORT=8080
EXPOSE 8080
CMD ["chat"]
