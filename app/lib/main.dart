import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:permission_handler/permission_handler.dart';
import 'dart:convert';
import 'dart:async';

void main() {
  runApp(const GustavApp());
}

class GustavApp extends StatelessWidget {
  const GustavApp({Key? key}) : super(key: key);

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      debugShowCheckedModeBanner: false,
      title: 'Gustav Hand Controller',
      theme: ThemeData(
        brightness: Brightness.dark,
        primaryColor: Colors.cyan,
        scaffoldBackgroundColor: const Color(0xFF121212),
      ),
      home: const HandControlScreen(),
    );
  }
}

class HandControlScreen extends StatefulWidget {
  const HandControlScreen({Key? key}) : super(key: key);

  @override
  State<HandControlScreen> createState() => _HandControlScreenState();
}

class _HandControlScreenState extends State<HandControlScreen> {
  BluetoothDevice? _targetDevice;
  BluetoothCharacteristic? _controlCharacteristic;
  bool _isConnected = false;
  bool _isHandClosed = false;
  bool _isScanning = false;
  StreamSubscription? _scanSubscription;

  final String _serviceUuid = "4fa2c730-13a1-11eb-adc1-0242ac120002";
  final String _characteristicUuid = "4fa2c9b0-13a1-11eb-adc1-0242ac120002";

  @override
  void initState() {
    super.initState();
    _requestPermissionsAndScan();
  }

  @override
  void dispose() {
    _scanSubscription?.cancel();
    super.dispose();
  }

  void _requestPermissionsAndScan() async {
    Map<Permission, PermissionStatus> statuses = await [
      Permission.bluetoothScan,
      Permission.bluetoothConnect,
      Permission.location,
    ].request();

    if (statuses[Permission.bluetoothScan] == PermissionStatus.granted &&
        statuses[Permission.bluetoothConnect] == PermissionStatus.granted) {
      _startBluetoothScan();
    } else {
      debugPrint("[PERMISSIONS] Разрешения не получены!");
    }
  }

  void _startBluetoothScan() async {
    if (_isScanning || _isConnected) return;

    setState(() {
      _isScanning = true;
    });

    debugPrint("[BLE] Начинаем СВЕРХНАДЕЖНЫЙ поиск по имени устройства...");

    try {
      _scanSubscription = FlutterBluePlus.scanResults.listen((results) async {
        for (ScanResult result in results) {
          // Читаем имя устройства из трех возможных источников BLE
          String name = result.device.platformName.trim();
          String advName = result.advertisementData.advName.trim();

          debugPrint("[SCAN LOG] Найдено устройство в эфире: '$name' / '$advName'");

          // Если имя совпадает с Густавом — залетаем на подключение
          if (name.contains("Gustav") || advName.contains("Gustav")) {
            debugPrint("[BLE] РОБО-РУКА ОБНАРУЖЕНА! Останавливаем скан и подключаемся...");
            await FlutterBluePlus.stopScan();
            _connectToHand(result.device);
            break;
          }
        }
      });

      // Запускаем пустой скан без фильтров (сканируем ВООБЩЕ ВСЁ, как nRF Connect)
      await FlutterBluePlus.startScan(timeout: const Duration(seconds: 15));
    } catch (e) {
      debugPrint("[BLE] Ошибка сканирования: $e");
    } finally {
      Future.delayed(const Duration(seconds: 15), () {
        if (mounted && _isScanning) {
          setState(() {
            _isScanning = false;
          });
        }
      });
    }
  }

  void _connectToHand(BluetoothDevice device) async {
    try {
      debugPrint("[BLE] Подключаемся к ${device.platformName}...");
      await device.connect(autoConnect: false);

      debugPrint("[BLE] Опрашиваем внутренние UUID службы...");
      List<BluetoothService> services = await device.discoverServices();

      for (var service in services) {
        if (service.uuid.toString().toLowerCase() == _serviceUuid.toLowerCase()) {
          for (var characteristic in service.characteristics) {
            if (characteristic.uuid.toString().toLowerCase() == _characteristicUuid.toLowerCase()) {
              setState(() {
                _targetDevice = device;
                _controlCharacteristic = characteristic;
                _isConnected = true;
                _isScanning = false;
              });
              debugPrint("[BLE] СВЯЗЬ УСТАНОВЛЕНА! УПРАВЛЕНИЕ ГОТОВО.");
              return;
            }
          }
        }
      }
    } catch (e) {
      debugPrint("[BLE] Ошибка коннекта: $e");
      setState(() {
        _isConnected = false;
        _isScanning = false;
      });
    }
  }

  void _sendHandCommand(String command) async {
    if (_controlCharacteristic != null && _isConnected) {
      try {
        await _controlCharacteristic!.write(utf8.encode(command));
        debugPrint("[BLE] Отправлено: $command");
      } catch (e) {
        debugPrint("[BLE] Ошибка отправки: $e");
      }
    }
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text("GUSTAV // CORE CONTROL"),
        centerTitle: true,
        backgroundColor: Colors.transparent,
        elevation: 0,
      ),
      body: Container(
        padding: const EdgeInsets.all(24.0),
        child: Column(
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Card(
              color: const Color(0xFF1E1E1E),
              shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
              child: Padding(
                padding: const EdgeInsets.all(20.0),
                child: Row(
                  children: [
                    Icon(
                      _isConnected ? Icons.bolt : Icons.sync_disabled,
                      color: _isConnected ? Colors.cyan : Colors.amber,
                      size: 32,
                    ),
                    const SizedBox(width: 16),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            _isConnected ? "HARDWARE ONLINE" : "HARDWARE DISCONNECTED",
                            style: TextStyle(
                              fontWeight: FontWeight.bold,
                              color: _isConnected ? Colors.cyan : Colors.amber,
                            ),
                          ),
                          const SizedBox(height: 4),
                          Text(
                            _isConnected
                                ? "Connected to Gustav_Hand"
                                : (_isScanning ? "Scanning inside app..." : "Scan stopped / Idle"),
                            style: const TextStyle(color: Colors.grey, fontSize: 12),
                          ),
                        ],
                      ),
                    ),
                  ],
                ),
              ),
            ),
            Center(
              child: AnimatedContainer(
                duration: const Duration(milliseconds: 300),
                padding: const EdgeInsets.all(40),
                decoration: BoxDecoration(
                  shape: BoxShape.circle,
                  color: _isHandClosed ? Colors.cyan.withOpacity(0.05) : Colors.redAccent.withOpacity(0.05),
                  border: Border.all(
                    color: _isHandClosed ? Colors.cyan : Colors.redAccent,
                    width: 2,
                  ),
                ),
                child: Icon(
                  _isHandClosed ? Icons.front_hand : Icons.pan_tool_alt,
                  size: 100,
                  color: _isHandClosed ? Colors.cyan : Colors.redAccent,
                ),
              ),
            ),
            Column(
              children: [
                ElevatedButton(
                  onPressed: () {
                    setState(() {
                      _isHandClosed = !_isHandClosed;
                    });
                    _sendHandCommand(_isHandClosed ? "C" : "O");
                  },
                  style: ElevatedButton.styleFrom(
                    backgroundColor: _isHandClosed ? Colors.cyan : Colors.transparent,
                    foregroundColor: _isHandClosed ? Colors.black : Colors.white,
                    side: const BorderSide(color: Colors.cyan, width: 2),
                    padding: const EdgeInsets.symmetric(vertical: 20),
                    shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)),
                    textStyle: const TextStyle(fontSize: 18, fontWeight: FontWeight.bold, letterSpacing: 1.2),
                  ),
                  child: Row(
                    mainAxisAlignment: MainAxisAlignment.center,
                    children: [
                      Icon(_isHandClosed ? Icons.lock_open : Icons.lock),
                      const SizedBox(width: 10),
                      Text(_isHandClosed ? "RELEASE GRIP" : "EXECUTE GRIP"),
                    ],
                  ),
                ),
                const SizedBox(height: 12),
                TextButton.icon(
                  onPressed: _isScanning ? null : _startBluetoothScan,
                  icon: _isScanning
                      ? const SizedBox(width: 16, height: 16, child: CircularProgressIndicator(strokeWidth: 2, color: Colors.grey))
                      : const Icon(Icons.search, size: 18),
                  label: Text(
                      _isScanning ? "SCANNING..." : "RETRY BLE SCAN",
                      style: const TextStyle(color: Colors.grey)
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }
}