from debian

RUN apt update && apt install -y make gcc

WORKDIR /mnt

CMD ["bash"]
