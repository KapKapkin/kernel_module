# Виртуальный сетевой интерфейс vnet0

Модуль ядра Linux, создающий виртуальный сетевой интерфейс `vnet0`.
IP-адрес задаётся через `/proc/vnet_ip`, интерфейс отвечает на ICMP ping-запросы.

## Сборка

```bash
make
```

## Загрузка модуля

```bash
sudo insmod main.ko
```

После загрузки создаётся:
- сетевой интерфейс `vnet0` (IP по умолчанию: `10.0.0.1`)
- файл `/proc/vnet_ip` для управления IP-адресом

## Настройка интерфейса

```bash
sudo ip link set vnet0 up
sudo ip addr add 10.0.0.1/24 dev vnet0
```

## Управление IP через procfs

```bash
# Посмотреть текущий IP
cat /proc/vnet_ip

# Задать новый IP
echo "192.168.100.1" | sudo tee /proc/vnet_ip

# Переназначить адрес на интерфейсе после смены
sudo ip addr flush dev vnet0
sudo ip addr add 192.168.100.1/24 dev vnet0
```

## Проверка ping

```bash
ping -c 3 10.0.0.1
```

## Выгрузка модуля

```bash
sudo rmmod main
```

## Логи

```bash
dmesg | grep vnet
```
