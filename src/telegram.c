
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <qrencode.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>

#include "merc.h"
#include "sha256.h"


#define TG_SERVER_DOMAIN "127.0.0.1"
#define TG_PORT "8080"

const char* tg_server_domain = NULL;
const char* tg_port = NULL;

typedef enum {
    TG_IDLE,
    TG_CONNECTING,
    TG_CONNECTED,
    TG_ERROR
} TgState;

#define MAX_PENDING_REQUESTS 64

typedef struct {
    int message_id;        // ID запроса, который мы отправили в Go
    int waiting_player_id; // ID игрока, который ждет ответ
	char code[8];
    time_t start_time;     // Время отправки (для очистки таймаутов)
} TG_PENDING_REQUEST;

TG_PENDING_REQUEST tg_pending[MAX_PENDING_REQUESTS];


int tg_sock = -1; // Дескриптор внешнего сокета (-1, если запроса нет)
TgState tg_state = TG_IDLE;

int tg_message_id = 0;

void tg_connect(); 
void tg_send(const char *data, int len); 
void tg_draw_qr(CHAR_DATA *ch, const char *hash_hex); 

// Тайминги переподключения в секундах: 1с, 5с, 15с, 30с, 1м, 2м, 5м, 10м
static const int tg_reconnect_intervals[] = { 1, 5, 15, 30, 60, 120, 300, 600 };
#define TG_MAX_RECONNECT_STEPS (sizeof(tg_reconnect_intervals) / sizeof(tg_reconnect_intervals[0]))

static int tg_reconnect_step = 0;   // Текущий шаг в массиве интервалов
static time_t tg_next_connect_time = 0; // Время, когда нужно сделать следующую попытку


// Инициализация таблицы (вызовите в boot_telegram)
void init_tg_table() {
    int i;
    for (i = 0; i < MAX_PENDING_REQUESTS; i++) {
        tg_pending[i].message_id = -1;
        tg_pending[i].waiting_player_id = 0;
        tg_pending[i].start_time = 0;
		memcpy(tg_pending[i].code, "00000000", 8);
    }
}

void boot_telegram() {

	// const char *text = "https://example.com";
	const char *text = "https://t.me/triviabot?startgroup=WdnqzGBhC6qy";
	QRcode *qr = QRcode_encodeString(text, 0, QR_ECLEVEL_L, QR_MODE_8, 1);

	if (qr == NULL) {
        printf("Ошибка генерации QR-кода!\n");
		return;
    }

    tg_server_domain = getenv("CHAT_HOST") ? getenv("CHAT_HOST") : TG_SERVER_DOMAIN;
    tg_port = getenv("CHAT_PORT") ? getenv("CHAT_PORT") : TG_PORT;


    char buf[MAX_INPUT_LENGTH];

    sprintf(buf, "Connecting to astral...");


	int x, y;

    // Верхняя рамка (белая зона)
    for (x = 0; x < qr->width + 4; x++) printf("%c", 0xDB);
    printf("\n");

    // Шагаем по 2 строки вертикали для уменьшения размера в 2 раза
    for (y = 0; y < qr->width; y += 2) {
        printf("%c%c", 0xDB, 0xDB); // Левая белая рамка

        for (x = 0; x < qr->width; x++) {
            int top = qr->data[y * qr->width + x] & 1;
            int bottom = (y + 1 < qr->width) ? (qr->data[(y + 1) * qr->width + x] & 1) : 0;

            // Логика для ТЕМНОЙ темы (текст белый, фон черный)
            if (top && bottom) {
                printf("%c", 0x20); // Оба черные -> пробел
            } else if (top && !bottom) {
                printf("%c", 0xDC); // Верх черный, низ белый -> нижний блок
            } else if (!top && bottom) {
                printf("%c", 0xDF); // Верх белый, низ черный -> верхний блок
            } else {
                printf("%c", 0xDB); // Оба белые -> полный блок
            }
        }

        printf("%c%c\n", 0xDB, 0xDB); // Правая белая рамка
    }

    // Нижняя рамка (белая зона)
    for (x = 0; x < qr->width + 4; x++) printf("%c", 0xDB);
    printf("\n");

    QRcode_free(qr);

	init_tg_table();
	tg_connect();

    log_string(buf);
}

void tg_connect() {
    if (tg_state != TG_IDLE) {
        // Запрос уже выполняется, обрабатываем очередь или игнорируем
        return; 
    }

	struct addrinfo hints, *res_dns;	
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;       // Ищем IPv4 адрес (или AF_UNSPEC для IPv4/IPv6)
    hints.ai_socktype = SOCK_STREAM; // Нам нужен TCP

	printf("Попытка резолвинга домменого имени: %s\n", tg_server_domain);
    int dns_res = getaddrinfo(tg_server_domain, tg_port, &hints, &res_dns);
    if (dns_res != 0) {
        fprintf(stderr, "Ошибка DNS-резолва: %s\n", gai_strerror(dns_res));
        return;
    }


    tg_sock = socket(AF_INET, SOCK_STREAM, 0);

    // Делаем сокет неблокирующим
    fcntl(tg_sock, F_SETFL, O_NONBLOCK);



    int res = connect(tg_sock, res_dns->ai_addr,  res_dns->ai_addrlen);
    if (res < 0 && errno == EINPROGRESS) {
        // Подключение началось в фоне
        tg_state = TG_CONNECTING;
        printf("Начато фоновое подключение к внешнему серверу...\n");
    } else if (res == 0) {
        // Подключение произошло мгновенно (редко, но бывает)
        tg_state = TG_CONNECTED;
    } else {
        // Ошибка (например, сети вообще нет)
        printf("Ошика установки соединения с tg-chat");
        close(tg_sock);
        tg_state = TG_IDLE;
    }
}

void tg_handle() {
    int i;
    time_t now = time(NULL);

    // 1. Очистка старых зависших запросов игроков по таймауту (60 секунд)
    for (i = 0; i < MAX_PENDING_REQUESTS; i++) {
        if (tg_pending[i].message_id != -1 && (now - tg_pending[i].start_time > 60)) {
            tg_pending[i].message_id = -1; 
        }
    }

    // =========================================================================
    // АВТОМАТИЧЕСКОЕ ПЕРЕПОДКЛЮЧЕНИЕ С ДИНАМИЧЕСКИМ ИНТЕРВАЛОМ
    // =========================================================================
    if (tg_state == TG_IDLE) {
        // Если это самый первый запуск или связь только что оборвалась
        if (tg_next_connect_time == 0) {
            tg_next_connect_time = now; 
        }

        // Если подошло время для очередной попытки
        if (now >= tg_next_connect_time) {
            char buf[MAX_INPUT_LENGTH];
            sprintf(buf, "TG: Reconnect attempt (Step %d, interval %d sec)...", 
                    tg_reconnect_step + 1, tg_reconnect_intervals[tg_reconnect_step]);
            log_string(buf);

            tg_connect(); // Вызываем вашу стандартную функцию подключения

            // Вычисляем время для СЛЕДУЮЩЕЙ попытки (на случай, если текущая провалится)
            int current_interval = tg_reconnect_intervals[tg_reconnect_step];
            tg_next_connect_time = now + current_interval;

            // Увеличиваем шаг для следующего раза, но не превышаем максимальный (10 минут)
            if (tg_reconnect_step < TG_MAX_RECONNECT_STEPS - 1) {
                tg_reconnect_step++;
            }
        }
        return; // Пока мы в IDLE или коннектимся в фоне, делать нечего
    }
    // =========================================================================


    // 3. Режим фонового подключения (TG_CONNECTING)
    if (tg_state == TG_CONNECTING) {
        struct timeval tv = {0, 0};
        fd_set write_fds;
        FD_ZERO(&write_fds);
        FD_SET(tg_sock, &write_fds);

        int res = select(tg_sock + 1, NULL, &write_fds, NULL, &tv);
        if (res > 0 && FD_ISSET(tg_sock, &write_fds)) {
            int so_error = 0;
            socklen_t len = sizeof(so_error);
            getsockopt(tg_sock, SOL_SOCKET, SO_ERROR, &so_error, &len);

            if (so_error == 0) {
                log_string("TG: Persistent connection established successfully!");
                tg_state = TG_CONNECTED;
                
                // Связь восстановлена: сбрасываем бэкэнд-таймеры в исходное состояние
                tg_reconnect_step = 0;
                tg_next_connect_time = 0;
            } else {
                // Ошибка фонового коннекта (например, Connection Refused)
                close(tg_sock);
                tg_sock = -1;
                tg_state = TG_IDLE; 
            }
        } else if (res < 0) {
            close(tg_sock);
            tg_sock = -1;
            tg_state = TG_IDLE;
        }
        return;
    }


    // 4. РЕЖИМ ЧТЕНИЯ ДАННЫХ (TG_CONNECTED)
    if (tg_state == TG_CONNECTED && tg_sock != -1) {
        struct timeval tv = {0, 0};
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(tg_sock, &read_fds);

        int res = select(tg_sock + 1, &read_fds, NULL, NULL, &tv);
        if (res > 0 && FD_ISSET(tg_sock, &read_fds)) {
            
            while (1) {
                char recv_buf[MAX_STRING_LENGTH];
                memset(recv_buf, 0, sizeof(recv_buf));

                int nBytes = recv(tg_sock, recv_buf, sizeof(recv_buf) - 1, 0);

                if (nBytes > 0) {
                    if (nBytes >= 8) {
                        int r_message_id = 0;
                        int r_status = 0;

                        memcpy(&r_message_id, recv_buf, 4);
                        memcpy(&r_status, recv_buf + 4, 4);
                        char *r_text = recv_buf + 8;
                        recv_buf[nBytes] = '\0';

						if (r_status == 2) {
							DESCRIPTOR_DATA *d;
							CHAR_DATA *wch;

							/* Рассылаем полученный текст всем игрокам, находящимся в MUD в онлайне */
							SLIST_FOREACH(d, &descriptor_list, link) {
								if (d->connected == CON_PLAYING && (wch = CH(d)) != NULL) {
									if (!IS_NPC(wch)) {
                                    	/* КРИТИЧЕСКИЙ ФИЛЬТР: Если у игрока канал выключен, пропускаем его */
                                    	if (IS_SET(wch->comm, COMM_NOASTRAL)) {
                                        	continue;
                                    	}

                                    	/* Если у игрока глобально выключены все каналы (стандарт Merc/ROM) */
                                    	if (IS_SET(wch->comm, COMM_NOCHANNELS)) {
                                        	continue;
                                    	}
										/* Выводим сообщение в формате MUD (например, желтым цветом {Y) */
										send_to_char("{Y", wch);
										send_to_char(r_text, wch);
										send_to_char("{x\n\r", wch);
									}
								}
							}
							continue; /* Переходим к следующему пакету в буфере сокета */
						}

                        int target_player_id = 0;
						char code[8] = {"0000000"};
                        for (i = 0; i < MAX_PENDING_REQUESTS; i++) {
                            if (tg_pending[i].message_id == r_message_id) {
                                target_player_id = tg_pending[i].waiting_player_id;
								memcpy(code, tg_pending[i].code, 8); 
                                tg_pending[i].message_id = -1; 
                                break;
                            }
                        }

                        if (target_player_id > 0) {
                            DESCRIPTOR_DATA *d;
                            CHAR_DATA *wch;

                            /* Используем обычный макрос для чтения списка без удаления элементов */
                            SLIST_FOREACH(d, &descriptor_list, link) {
                                /* Проверяем, что персонаж в игре */
                                if (d->connected == CON_PLAYING && (wch = CH(d)) != NULL) {
                                    if (!IS_NPC(wch) && wch->id == target_player_id) {
                                        if (r_status == 1) {
											tg_draw_qr(wch, code);
                                        } else {
                                            send_to_char("{RОшибка авторизации: доступ отклонен.{x\n\r", wch);
                                        }
                                        break; /* Игрок найден, выходим из цикла */
                                    }
                                }
                            }
                        }


                    }
                    continue; 
                } 
                else if (nBytes == 0) {
                    log_string("TG: Connection closed by remote server.");
                    close(tg_sock);
                    tg_sock = -1;
                    tg_state = TG_IDLE;
                    tg_next_connect_time = time(NULL); // Начнем реконнект немедленно
                    break;
                } 
                else {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        break; 
                    } else {
                        log_string("TG: Socket read error. Closing connection.");
                        close(tg_sock);
                        tg_sock = -1;
                        tg_state = TG_IDLE;
                        tg_next_connect_time = time(NULL);
                        break;
                    }
                }
            }
        }
    }
}


void tg_draw_qr(CHAR_DATA *ch, const char *hash_hex) {

	// Генерация TG-ссылки
	char tg_link[512];
	sprintf(tg_link, "https://t.me/ba1der_bot?start=%.8s", hash_hex);
	printf("%s\n", tg_link);
	QRcode *qr = QRcode_encodeString(tg_link, 0, QR_ECLEVEL_L, QR_MODE_8, 1);

	if (qr == NULL) {
		send_to_char("Ошибка генерации квадрата\r\n", ch);
		return;
    }

    char arg[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
	char *ptr = buf;

	int x, y;
    // Выводим QR-код в консоль 
    // Матрица qr->data содержит ширину qr->width модулей (пикселей) 
    ptr += sprintf(ptr, "\n"); 
    for (y = 0; y < qr->width; y++) { 
        for (x = 0; x < qr->width; x++) { 
            // Младший бит (0x01) отвечает за цвет пикселя: 1 — черный, 0 — белый 
            if (qr->data[y * qr->width + x] & 1) { 
                ptr += sprintf(ptr, "\033[30;47m..\033[0m"); // Черный пиксель (два блока для квадратных пропорций) 
            } else { 
                ptr += sprintf(ptr, "  "); // Белый пиксель (два пробела) 
            } 
        } 
        ptr += sprintf(ptr, "\n"); 
    }

	send_to_char(buf, ch);

    QRcode_free(qr);
	return;
}

void do_telegram(CHAR_DATA *ch, char *argument)
{
    if (tg_state != TG_CONNECTED || tg_sock == -1) {
		send_to_char("Не удалось установить связь с астралом, магнитные бури\r\n", ch);
		tg_connect();
		return;
	}

    // Запоминаем, какой игрок ждет этот message_id
    int slot = -1;
    int i;
    for (i = 0; i < MAX_PENDING_REQUESTS; i++) {
        if (tg_pending[i].message_id == -1) {
            slot = i;
            break;
        }
    }

    if (slot == -1) {
        send_to_char("Сервер перегружен запросами, повторите попытку позже.\n\r", ch);
        return;
    }

    tg_pending[slot].message_id = tg_message_id;
    tg_pending[slot].waiting_player_id = ch->id;
    tg_pending[slot].start_time = time(NULL);

    //CHAR_DATA *victim;



	char buffer[MAX_INPUT_LENGTH];
	int offset = 0;

	// 0. Записываем ID сообщения (4 байта)
	memcpy(buffer + offset, &tg_message_id, sizeof(tg_message_id));
	offset += sizeof(tg_message_id);

	// 1. Записываем ID (4 байта)
	int id = ch->id;
	memcpy(buffer + offset, &id, sizeof(id));
	offset += sizeof(id);

	// 2. Записываем Время (4 байта)
	int t = (int)time(NULL);
	memcpy(buffer + offset, &t, sizeof(t));
	offset += sizeof(t);

	// --- ГЕНЕРАЦИЯ ХЭША НА СИ ---
	// Для хэша Си должен посчитать SHA-256 от (ID + Время + Имя).
	// Сделаем временный буфер для подсчета хэша
	char hash_src[256];
	int src_len = sprintf(hash_src, "%d%d%s", ch->id, t, ch->name);
	//printf("HASH: '%s' | Длина: %d\n", hash_src, src_len);

	unsigned char hash[32];
	calc_sha256_pure(hash_src, hash); // Считаем чистые 32 байта хэша
	// ----------------------------

	// 3. Записываем сырой хэш (32 байта) прямо в основной buffer
	memcpy(buffer + offset, hash, 32);
	offset += 32;

	// 4. Записываем Имя (копируем строку вместе с её родным \x00 на конце)
	int name_len = strlen(ch->name);
	memcpy(buffer + offset, ch->name, name_len + 1); // +1 захватывает нуль-терминатор
	offset += name_len + 1;

	const char hex_chars[] = "0123456789abcdef";
	for(i = 0; i < 4; i++) {
    	// Старшие 4 бита байта (первый HEX-символ)
    	tg_pending[slot].code[i * 2]     = hex_chars[(hash[i] >> 4) & 0x0F];
    
    	// Младшие 4 бита байта (второй HEX-символ)
    	tg_pending[slot].code[i * 2 + 1] = hex_chars[hash[i] & 0x0F];
	}


	// Отправим данные в чат-бот
	tg_send(buffer, offset);

	send_to_char("В небе происходит какое-то движение, облака приобретают форму...\n\r", ch);

	return;

/*
    if ((victim = get_char_world(ch, arg)) == NULL || IS_NPC(victim))
    {
		send_to_char("Таких нет в этом мире.\n\r", ch);
		return;
    }

    if (get_trust(victim) >= get_trust(ch))
    {
	send_to_char("А не страшно? Больно же будет...\n\r", ch);
	return;
    }

    if (IS_SET(victim->comm, COMM_NOTITLE))
    {
	REMOVE_BIT(victim->comm, COMM_NOTITLE);
	send_to_char("{RБоги вернули тебе право выбирать себе титул.{x\n\r",
		     victim);
	send_to_char("NOTITLE removed.\n\r", ch);
	sprintf(buf, "$N возвращает %s право выбирать себе титул",
		cases(victim->name, 2));
	wiznet(buf, ch, NULL, WIZ_PENALTIES, WIZ_SECURE, 0);
	victim->pcdata->notitle = 0;
    }
    else
    {
	victim->pcdata->notitle = get_next_seconds(argument, ch);
	SET_BIT(victim->comm, COMM_NOTITLE);
	send_to_char("{RБоги отобрали у тебя право выбирать себе титул.{x\n\r",
		     victim);
	send_to_char("NOTITLE set.\n\r", ch);
	sprintf(buf, "$N лишает %s право выбирать себе титул.",
		cases(victim->name, 1));
	wiznet(buf, ch, NULL, WIZ_PENALTIES, WIZ_SECURE, 0);
    }

    return;
*/
}

void tg_send_data(const char *data, int total_to_send) {
    size_t total_sent = 0;

    while (total_sent < total_to_send) {
        ssize_t bytes_sent = send(tg_sock, data + total_sent, total_to_send - total_sent, 0);

        if (bytes_sent < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // Буфер переполнен, нужно подождать, пока сокет снова станет writable
                // В реальном приложении здесь нужно сохранить остаток данных 
                // и выйти из функции, чтобы вернуться сюда при следующем событии записи.
                printf("Буфер полон, ждем...\n");
                return; 
            } else if (errno == EINTR) {
                // Системный вызов прерван сигналом, пробуем еще раз
                continue;
            } else {
                // Реальная ошибка отправки (например, оборвалось соединение)
                perror("Ошибка при отправке данных");
                close(tg_sock);
                tg_state = TG_IDLE;
                return;
            }
        }

        total_sent += bytes_sent;
    }

    printf("Data (%zu b) successful sent!\n", total_sent);
}


void tg_send(const char *data, int data_len) {

	if (tg_state == TG_IDLE) {
		tg_connect();
	}

    if (tg_state == TG_CONNECTING) {
        int so_error;
        socklen_t len = sizeof(so_error);

        // Проверяем, не произошло ли ошибки при асинхронном коннекте
        if (getsockopt(tg_sock, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0) {
            perror("Ошибка getsockopt");
            close(tg_sock);
            tg_state = TG_IDLE;
            return;
        }

        if (so_error == 0) {
            printf("Соединение успешно установлено!\n");
            tg_state = TG_CONNECTED;
        } else {
            fprintf(stderr, "Ошибка подключения: %s\n", strerror(so_error));
            close(tg_sock);
            tg_state = TG_IDLE;
            return;
        }
    }

    if (tg_state == TG_CONNECTED) {
        // Теперь можно отправлять данные!
		tg_message_id++;
        tg_send_data(data, data_len);
    }
}

void tg_send_ooc(const char *name, const char *buf){
    if (tg_state == TG_CONNECTED && tg_sock >= 0) 
    {
        char tg_buf[MAX_STRING_LENGTH];
        char binary_packet[MAX_STRING_LENGTH + 44]; 
        int offset = 0;
        int msg_id = 0;  
        int status = 3;  /* Статус 3 — Трёп из MUD в Telegram */
        int timestamp = (int)time(NULL); /* Запишем текущее время в заголовок */
        int text_len;

        /* Собираем чистую строку: Имя: Сообщение */
        sprintf(tg_buf, "%s: %s", name, buf);
        text_len = strlen(tg_buf);

        /* --- ГЕНЕРАЦИЯ БИНАРНОЙ ПОДПИСИ ДЛЯ ЧАТА --- */
        char hash_src[MAX_STRING_LENGTH + 64];
        /* Соль должна быть идентичной на Си и на Go */

        /* --- БЕЗОПАСНОЕ ЧТЕНИЕ СОЛИ ИЗ ОКРУЖЕНИЯ (ENV) --- */
        /* Читаем переменную, которую вы прописали на сервере */
        const char *salt = getenv("SERVER_SALT"); 
        
        /* Защита: если в env переменная не найдена, берем дефолтную заглушку */
        if (salt == NULL || strlen(salt) == 0) {
            salt = ""; 
        }
		printf("Salt: %s\n", salt);
        
        /* Собираем сырую строку для хэширования */
        int src_len = sprintf(hash_src, "%d%d%s%s", msg_id, status, tg_buf, salt);
        
        unsigned char hash[32];
        calc_sha256_pure(hash_src, hash); /* Считаем чистые 32 байта хэша */
        /* ------------------------------------------- */

        /* 1. Записываем Message ID (4 байта) */
        memcpy(binary_packet + offset, &msg_id, 4);
        offset += 4;

        /* 2. Записываем Статус 3 (4 байта) */
        memcpy(binary_packet + offset, &status, 4);
        offset += 4;

        /* 3. Записываем Время (4 байта) */
        memcpy(binary_packet + offset, &timestamp, 4);
        offset += 4;

        /* 4. Записываем 32 байта посчитанного хэша подписи */
        memcpy(binary_packet + offset, hash, 32);
        offset += 32; /* Теперь offset равен ровно 44! */

        /* 5. Записываем сам текст сообщения с нуль-терминатором \x00 */
        memcpy(binary_packet + offset, tg_buf, text_len + 1);
        offset += text_len + 1;

        /* Отправляем защищенный пакет */
        tg_send(binary_packet, offset);
	}
}

int connect_chat() {
    int sock = 0;
    struct sockaddr_in serv_addr;
    char *message = "Hello from C client";
    char buffer[1024] = {0};

    // 1. Создание TCP-сокета
    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        printf("\n Ошибка создания сокета \n");
        return -1;
    }

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(atoi(tg_port));

    // 2. Преобразование IP-адреса из текста в бинарный формат
    if (inet_pton(AF_INET, tg_server_domain, &serv_addr.sin_addr) <= 0) {
        printf("\n Неверный адрес или адрес не поддерживается \n");
        return -1;
    }

    // 3. Подключение к серверу
    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        printf("\n Ошибка соединения (Connection Failed) \n");
        return -1;
    }

    // 4. Отправка данных
    send(sock, message, strlen(message), 0);
    printf("Сообщение отправлено серверу\n");

    // 5. Получение ответа от сервера
    read(sock, buffer, 1024);
    printf("Ответ от сервера: %s\n", buffer);

    // 6. Закрытие соединения
    close(sock);
    return 0;
}

