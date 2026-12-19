import 'dart:async';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

void main() => runApp(const Pulse());

class Pulse extends StatefulWidget {
  const Pulse({super.key});
  @override
  State<Pulse> createState() => _Pulse();
}

class _Pulse extends State<Pulse> {
  static const channel = MethodChannel('pulse');
  final ssid = TextEditingController(),
      password = TextEditingController(),
      settings = TextEditingController(text: "270,30,15");
  final token = TextEditingController(), chat = TextEditingController();
  final messages = GlobalKey<ScaffoldMessengerState>();
  late final Timer timer;
  Map data = {};
  int tab = 0;
  ThemeMode mode = ThemeMode.system;
  @override
  void initState() {
    super.initState();
    timer = Timer.periodic(const Duration(seconds: 2), (_) => call('read'));
    call('read');
  }

  @override
  void dispose() {
    timer.cancel();
    ssid.dispose();
    password.dispose();
    settings.dispose();
    token.dispose();
    chat.dispose();
    super.dispose();
  }

  Future<void> call(String method, [String? arg]) async {
    try {
      final result = await channel.invokeMethod(method, arg);
      if (method == 'read' && mounted) setState(() => data = result as Map);
      if (method == 'wifi') password.clear();
      if (method == 'save') {
        token.clear();
        chat.clear();
        messages.currentState?.showSnackBar(
          const SnackBar(content: Text("Đã lưu trên điện thoại")),
        );
      }
    } catch (e) {
      messages.currentState?.showSnackBar(
        SnackBar(
          content: Text(
            "Không thực hiện được $method. Kiểm tra quyền và dữ liệu.",
          ),
        ),
      );
    }
  }

  Widget item(String label, Object? value) => Card(
    child: ListTile(
      title: Text(label),
      trailing: Text(
        value?.toString() ?? '—',
        style: const TextStyle(fontSize: 19, fontWeight: FontWeight.w600),
      ),
    ),
  );
  @override
  Widget build(BuildContext context) {
    final samples = List<Map>.from(data['samples'] ?? []);
    final Map latest = samples.firstOrNull ?? {};
    final t = int.tryParse(latest['t'] ?? '');
    final stale =
        t == null || DateTime.now().millisecondsSinceEpoch ~/ 1000 - t > 30;
    final Map x = stale ? {} : latest;
    final pages = <List<Widget>>[
      [
        item('Gateway', data['status']),
        item('Tiếp xúc', {'1': 'Không đeo', '2': 'Đang đeo'}[x['wear']]),
        item('Nhịp tim · bpm', x['hr']),
        item('SpO₂ · %', x['oxygen']),
        item('Bước hôm nay', x['steps']),
        item('Pin · %', x['battery']),
        Text(
          t == null
              ? 'Chưa có dữ liệu'
              : 'Cập nhật ${DateTime.fromMillisecondsSinceEpoch(t * 1000)}',
        ),
      ],
      [
        for (final key in ['hr', 'oxygen', 'steps']) ...[
          Text(
            {
              'hr': 'Nhịp tim · bpm',
              'oxygen': 'SpO₂ · %',
              'steps': 'Bước chân',
            }[key]!,
          ),
          SizedBox(
            height: 130,
            child: CustomPaint(
              painter: Trend(
                samples.reversed
                    .map((e) => double.tryParse(e[key] ?? ''))
                    .toList(),
              ),
            ),
          ),
        ],
        const Text('Tối đa 120 mẫu gần đây. Khoảng trống là dữ liệu thiếu.'),
      ],
      [
        if ((data['events'] ?? []).isEmpty) const Text('Chưa ghi nhận SOS'),
        for (final e in data['events'] ?? [])
          Card(
            child: ListTile(
              title: Text(e['body']),
              subtitle: Text(
                'SQLite đã lưu · ' +
                    ([
                      'Đang chờ',
                      'Telegram trực tiếp',
                      'Gateway đang chờ',
                      'Gateway đã gửi',
                    ][int.parse(e['state'])]),
              ),
            ),
          ),
      ],
      [
        FilledButton(
          onPressed: () => call('permissions'),
          child: const Text('Cấp quyền BLE và thông báo'),
        ),
        TextButton(
          onPressed: () => call('gps'),
          child: const Text('Cho phép vị trí khi có thể'),
        ),
        OutlinedButton(
          onPressed: () => call('scan'),
          child: const Text('Quét SafePulse · 10 giây'),
        ),
        for (final addr in data['devices'] ?? [])
          ListTile(title: Text(addr), onTap: () => call('start', addr)),
        TextButton(
          onPressed: () => call('stop'),
          child: const Text('Dừng Gateway'),
        ),
        TextField(
          controller: settings,
          decoration: const InputDecoration(
            labelText: 'Ngưỡng (0,01 g), chu kỳ (s), OLED (s)',
          ),
        ),
        Wrap(
          children: [
            for (final e
                in {
                  'config': 'Áp dụng',
                  'defaults': 'Mặc định',
                  'measure': 'Đo ngay',
                  'sync': 'Đồng bộ giờ',
                }.entries)
              TextButton(
                onPressed: () => call(e.key, settings.text),
                child: Text(e.value),
              ),
          ],
        ),
        const Text(
          'Giữ nút chức năng 3 giây trước khi gửi Wi-Fi hoặc Bot. Đồng hồ chỉ lưu trong RAM.',
        ),
        TextField(
          controller: ssid,
          decoration: const InputDecoration(labelText: 'Wi-Fi 2,4 GHz'),
        ),
        TextField(
          controller: password,
          obscureText: true,
          decoration: const InputDecoration(labelText: 'Mật khẩu'),
        ),
        OutlinedButton(
          onPressed: () => call('wifi', ssid.text + '\n' + password.text),
          child: const Text('Gửi Wi-Fi'),
        ),
        OutlinedButton(
          onPressed:
              () => call('bot', token.text.trim() + '\n' + chat.text.trim()),
          child: const Text('Gửi Bot tới đồng hồ'),
        ),
        TextField(
          controller: token,
          obscureText: true,
          decoration: const InputDecoration(labelText: 'Bot token'),
        ),
        TextField(
          controller: chat,
          obscureText: true,
          decoration: const InputDecoration(labelText: 'Chat ID'),
        ),
        FilledButton(
          onPressed:
              () => call('save', token.text.trim() + '\n' + chat.text.trim()),
          child: const Text('Lưu cho Gateway Android'),
        ),
        Builder(
          builder:
              (ctx) => TextButton(
                onPressed: () async {
                  if (await showDialog<bool>(
                        context: ctx,
                        builder:
                            (c) => AlertDialog(
                              title: const Text(
                                'Xóa lịch sử đo và SOS đã gửi?',
                              ),
                              actions: [
                                TextButton(
                                  onPressed: () => Navigator.pop(c, false),
                                  child: const Text('Hủy'),
                                ),
                                TextButton(
                                  onPressed: () => Navigator.pop(c, true),
                                  child: const Text('Xóa'),
                                ),
                              ],
                            ),
                      ) ==
                      true)
                    call('clear');
                },
                child: const Text('Xóa lịch sử'),
              ),
        ),
      ],
    ];
    ThemeData theme(Brightness b) => ThemeData(
      useMaterial3: true,
      colorScheme: ColorScheme.fromSeed(seedColor: Colors.teal, brightness: b),
    );
    return MaterialApp(
      scaffoldMessengerKey: messages,
      theme: theme(Brightness.light),
      darkTheme: theme(Brightness.dark),
      themeMode: mode,
      home: Scaffold(
        appBar: AppBar(
          title: const Text('SafePulse C3'),
          actions: [
            IconButton(
              icon: const Icon(Icons.contrast),
              onPressed:
                  () => setState(
                    () =>
                        mode =
                            mode == ThemeMode.dark
                                ? ThemeMode.light
                                : ThemeMode.dark,
                  ),
            ),
          ],
        ),
        body: ListView(
          padding: const EdgeInsets.all(18),
          children: [
            ...pages[tab],
            const SizedBox(height: 24),
            const Text('Nguyên mẫu học tập · Chỉ số chưa hiệu chuẩn'),
          ],
        ),
        bottomNavigationBar: NavigationBar(
          selectedIndex: tab,
          onDestinationSelected: (i) => setState(() => tab = i),
          destinations: const [
            NavigationDestination(icon: Icon(Icons.watch), label: 'Đồng hồ'),
            NavigationDestination(icon: Icon(Icons.timeline), label: 'Lịch sử'),
            NavigationDestination(icon: Icon(Icons.sos), label: 'SOS'),
            NavigationDestination(icon: Icon(Icons.settings), label: 'Cài đặt'),
          ],
        ),
      ),
    );
  }
}

class Trend extends CustomPainter {
  final List<double?> values;
  Trend(this.values);
  @override
  void paint(Canvas canvas, Size size) {
    final valid = values.whereType<double>().toList()..sort();
    if (valid.isEmpty) return;
    final pen =
        Paint()
          ..color = Colors.teal
          ..strokeWidth = 2;
    Offset? prev;
    for (int i = 0; i < values.length; i++) {
      final v = values[i];
      if (v == null) {
        prev = null;
        continue;
      }
      final p = Offset(
        i * size.width / values.length,
        110 - 90 * (v - valid.first) / (1 + valid.last - valid.first),
      );
      canvas.drawCircle(p, 2, pen);
      if (prev != null) canvas.drawLine(prev, p, pen);
      prev = p;
    }
  }

  @override
  bool shouldRepaint(Trend old) => true;
}
