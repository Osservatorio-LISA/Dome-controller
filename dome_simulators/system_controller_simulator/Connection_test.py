""" 
this tests the http/tcp connection of Dome module 

It deals with sending IP and PORT to dome automatically and allow to send custom http requests.
It's like having a custom 'postman' in the project.

made by Alessandro Maryni
"""

#tcp libraries
import socket
#http libraries
import http.client
import json
from urllib.parse import urlencode, urlparse, parse_qs
from socket import gaierror #invalid IP / server non existing error
#thread library
import threading
#quitting
from sys import exit


DOME_IP = "192.xxx.xxx.xxx" # ADD IP HERE! 
DOME_PORT = 7000
shutdown_event = threading.Event()
# ======================================================================================== #
#                                               TCP                                        #
# ======================================================================================== #
def listen_for_msg(clientSocket, clientAddress): 
    if not clientSocket: return
    print("[ info ] starting tcp thread")
    try:
        while True:
            inputData : bytes = clientSocket.recv(4096)
            if inputData is None:
                continue
            if len(inputData) == 0:
                print(f"[ INFO ] Client {clientAddress} has disconnected")
                break
            else:
                print(f"[ MSG ] '{inputData.decode()}'")
    except Exception as e:
        print(f"[ TCP ERROR ] Errore durante la ricezione da {clientAddress}: {e}")
    finally:
        clientSocket.close() # <--- Chiude il socket in modo pulito quando il ciclo termina
        print(f"[ info ] tcp thread per {clientAddress} terminato")
# ======================================================================================== #
#                                               HTTP                                       #
# ======================================================================================== #
def http_fetch_request(http_host : str, http_method : str, http_url : str, params : dict = {}, body : dict = {}) -> tuple[bool, dict]:
    "" "make an http request """
    server = None
    try:
        # handle query params ex: http:/url?name=value&name_2=value_2
        #                                  ^          ^
        #                               start query  concatenation of queries
        path_with_params = http_url
        if params:
            param_string = urlencode(params)
            separator = "&" if "?" in http_url else "?"
            path_with_params = f"{http_url}{separator}{param_string}"
        
        # handle body if present
        body_bytes = None
        headers = {}
        if body:
            body_bytes = json.dumps(body).encode('utf-8')

            # aggiungiamo gli headers
            # dichiariamo che stiamo inviando un dato in formato json
            # dichiariamo quanto è lungo il body
            headers = {
                'Content-Type': 'application/json',
                'Content-Length': str(len(body_bytes))
            }

        # ------- set up connection ------- #
        server = http.client.HTTPConnection(http_host, timeout=5)
        print(f"sending: {path_with_params}")
        server.request(http_method, path_with_params, headers=headers , body=body_bytes)

        response = server.getresponse()
        status = response.status
        data   = response.read().decode()

        if 200 <= status < 300: # there is a class of informal response code "1xx" but we ignore it
            print(f"Success: {http_method} on {http_url} (Status: {status})")
            return True, {"status" : status, "data": data}
        else:
            print(f"Server failed: {http_method} on {http_url} (Status: {status})")
            return False, {"error": "status_fail", "status" : status, "data" : data }

    except TimeoutError:
        return False, {"error" : "timeout" }
    
    except gaierror:
        return False, {"error" : "invalid IP"}

    except http.client.HTTPException:
        return False, {"error" : "invalid http protocol"}
    
    except Exception as e:
        return False, {"error" : "unexpected" , "details": str(e) }
    
    finally:
        if server:
            server.close()
# ======================================================================================== #
def make_http_request():

    def parse_http_cmd(user_input : str):
        """Helper function to parse input string"""
        try:
            method , full_path = user_input.strip().split(" ", 1)
            parsed_path = urlparse(full_path)
            path = parsed_path.path

            query_params = {k: v[0] if len(v) == 1 else v for k, v in parse_qs(parsed_path.query).items()}
            return method , path, query_params
        except ValueError:
            return None, None, None
        except Exception as e:
            print(f"unexpected exception {e}")
            return None, None, None 
        
    print("[ info ] starting http thread")
    while True:
        user_input = input("\ninput: METHOD /path?query_params or 'exit'\n>>")
        if user_input.strip().lower() == "exit":
            print("closing program")
            shutdown_event.set()
            break
        if not user_input.strip():
            continue

        method , path , params = parse_http_cmd(user_input)
        if method is None or path is None:
            print(f"No method or path given")
            continue
        ok , data = http_fetch_request(DOME_IP, method, path, params=params)
        if not ok:
            print(f"[ HTTP ERROR ] reason: {data["error"]}")
        else:
            print(f"[ HTTP ] status: {data["status"]} , body: {data["data"]} ")
            
# ======================================================================================== #
#                                           ENTRY_POINT                                    #
# ======================================================================================== #
if __name__ == "__main__":
    serverSocket  = None
    serverPort    = DOME_PORT
    clientSocket  = None
    clientAddress = None

    # print IP address of the machine
    hostname  = socket.gethostname()
    server_ip = socket.gethostbyname(hostname)
    print(f"SERVER IP : {server_ip} : PORT: {serverPort}") #debug

    #starts the tcp server
    serverSocket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    serverSocket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    serverSocket.settimeout(1)
    serverSocket.bind(('0.0.0.0', serverPort))
    serverSocket.listen()

    #before establishing a TCP connection with DOME we must send our IP and port 
    ok , reason  = http_fetch_request(DOME_IP, "PUT", "/network/tcp-socket", params={"IP" : server_ip, "port" : serverPort })
    if not ok:
        print(f"[ ERROR ]could not set IP and port : {reason}, aborting")
        exit(1)
    print("[ HTTP ] ESP32 configured successfully!")

    input_thread = threading.Thread(target=make_http_request, name="HTTP request sender")
    input_thread.start()

    try:
        while not shutdown_event.is_set():
            try:
                # Usiamo variabili locali temporanee per evitare sovrascritture globali
                connection_data = serverSocket.accept()
                if connection_data:
                    new_client_socket, client_address = connection_data
                    print(f"[ INFO ] Nuova connessione da {client_address}")
                    
                    # Passiamo il socket specifico appena creato al thread dedicato
                    threading.Thread(
                        target=listen_for_msg, 
                        args=(new_client_socket, client_address), # <--- Nota l'uso della variabile locale
                        name="TCP message listener", 
                        daemon=True
                    ).start()

            except (TimeoutError, socket.timeout):
                # Il timeout è scaduto, nessuno si è connesso in questo secondo.
                pass 

            # Verifica se l'utente ha digitato 'exit' o se il thread di input è terminato
            if input_thread is not None and not input_thread.is_alive():
                print("[ INFO ] Thread di input terminato. Chiusura server...")
                break

    except KeyboardInterrupt:
        print("\n[ INFO ] Arresto richiesto tramite Ctrl+C")